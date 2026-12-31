// ARM64 operations for the Switch recompiled guest. See guest_fastpaths.py.
// Keep the SDK's reversed byte order and all 128 bits, including unused lanes.
#pragma once
#include <arm_neon.h>
#include <bit>
#include <cstdint>
#include <simde/x86/avx2.h>

namespace wtno::vmx {

// Only emitted at empty guest db16cyc instructions. The first short
// burst stays local. Never park a thread for a fixed amount of time.
void YieldIfPolling();
void WaitOnWord(const void* ptr, uint32_t observed);
inline void DelayHint() {
  static thread_local unsigned hints = 0;
  if ((++hints & 255) == 0) YieldIfPolling();
}

// Strong CAS, including seq_cst failure ordering. GCC can lower this to
// ldaxr/stlxr without the extra legacy __sync post-barrier on Cortex-A57.
template <class T, class U, class W>
inline bool StoreConditional(T* addr, U expected, W value) {
  T compare = static_cast<T>(expected);
  return __atomic_compare_exchange_n(addr, &compare, static_cast<T>(value), false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

// A complete guest lwarx/add/stwcx./bne retry loop. Keep the successful
// load in native byte order for the guest reservation. The arithmetic
// runs on the reversed word. LDAXR/STLXR provide the same ordering as
// AArch64 GCC's sequentially consistent compare-exchange loop.
inline uint32_t AddBE32(uint32_t* ptr, uint32_t delta) {
  uint32_t raw, value, failed;
  asm volatile("1: ldaxr %w0, [%3]\n\t"
               "rev %w1, %w0\n\t"
               "add %w1, %w1, %w4\n\t"
               "rev %w1, %w1\n\t"
               "stlxr %w2, %w1, [%3]\n\t"
               "cbnz %w2, 1b"
               : "=&r"(raw), "=&r"(value), "=&r"(failed)
               : "r"(ptr), "r"(delta) : "memory");
  return raw;
}

inline uint32_t ExchangeBE32(uint32_t* ptr, uint32_t value) {
  return __atomic_exchange_n(ptr, __builtin_bswap32(value), __ATOMIC_SEQ_CST);
}

using V = simde__m128i;

inline uint8x16_t Bytes(V v) { return std::bit_cast<uint8x16_t>(v); }
template <typename T>
inline V Pack(T v) { return std::bit_cast<V>(v); }

// lvx / stvx reverse the entire register, not each 32-bit component.
inline V Reverse(V x) {
  auto halves = vrev64q_u8(Bytes(x));
  return Pack(vextq_u8(halves, halves, 8));
}

inline V Permute(V a, V b, V control) {
  // Bit 4 selects the input. The low nibble selects a reversed byte.
  const uint8x16x2_t table = {{Bytes(a), Bytes(b)}};
  const auto idx = veorq_u8(vandq_u8(Bytes(control), vdupq_n_u8(31)), vdupq_n_u8(15));
  return Pack(vqtbl2q_u8(table, idx));
}

inline V PermuteOne(V a, V control) {
  // Identical operands: bit 4 selects the same table in either case.
  return Pack(vqtbl1q_u8(Bytes(a), vbicq_u8(vdupq_n_u8(15), Bytes(control))));
}

// AArch64 FCVTZS/FCVTZU truncate and saturate, mapping NaN to zero.
// Leave the original scale multiplication outside the conversion.
inline V ToSigned(simde__m128 x) {
  return Pack(vcvtq_s32_f32(std::bit_cast<float32x4_t>(x)));
}
inline V ToUnsigned(simde__m128 x) {
  return Pack(vcvtq_u32_f32(std::bit_cast<float32x4_t>(x)));
}

inline V ShiftBitsLeft(V a, V control) {
  // Carry from the previous host byte. Each destination has its own count.
  const auto x = Bytes(a);
  const auto before = vextq_u8(vdupq_n_u8(0), x, 15);
  const auto n = vreinterpretq_s8_u8(vandq_u8(Bytes(control), vdupq_n_u8(7)));
  return Pack(vorrq_u8(vshlq_u8(x, n), vshlq_u8(before, vsubq_s8(n, vdupq_n_s8(8)))));
}

inline constexpr uint8x16_t kIndices = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};

template <bool Left>
inline V Partial(V input, uint32_t address) {
  // lvlx and lvrx use a descending byte index. Indices outside the
  // aligned input become zero, including underflow on the right side.
  const auto start = vdupq_n_u8((address & 15u) + (Left ? 15u : 255u));
  return Pack(vqtbl1q_u8(Bytes(input), vsubq_u8(start, kIndices)));
}

// lfs: one volatile 4-byte read, keeping the byte swap in the FP register
// file. The original float-to-double conversion stays in the guest source.
inline float LoadBEFloat(const volatile void* ptr) {
  float value;
  asm volatile("ldr %s0, %1\n\trev32 %0.8b, %0.8b"
               : "=w"(value) : "m"(*static_cast<const volatile uint32_t*>(ptr)));
  return value;
}

// Direct guest stores can start on any byte. Describe the touched bytes
// without assuming host alignment or aliasing them as an aligned scalar.
template <typename T>
struct __attribute__((packed, may_alias)) StoreSlot {
  T value;
};

inline void StoreBEFloat(volatile void* ptr, float value) {
  // stfs/stfsx: the original conversion has already rounded to float.
  // Reverse the bits in a SIMD register and issue one 4-byte store.
  asm volatile("rev32 %0.8b, %0.8b\n\tstr %s0, %1"
               : "+w"(value), "=m"(*static_cast<volatile StoreSlot<uint32_t>*>(ptr)));
}

inline bool DirectVectorStore(uint32_t ea) {
  // stvlx/stvrx stay within a single aligned 16-byte guest block.
  return ea < 0x7FC00000u || (ea >= 0x80000000u && ea < 0xA0000000u);
}

template <bool Left, typename T>
inline void StoreChunk(uint8_t*& dst, const uint8_t*& src) {
  if constexpr (Left) src -= sizeof(T);
  else dst -= sizeof(T);
  T x;
  __builtin_memcpy(&x, src, sizeof(x));
  reinterpret_cast<volatile StoreSlot<T>*>(dst)->value = std::byteswap(x);
  if constexpr (Left) dst += sizeof(T);
  else src += sizeof(T);
}

template <bool Left>
inline void StorePartial(uint8_t* dst, uint32_t ea, const uint8_t* src) {
  // Never read the destination or touch bytes outside the requested
  // interval. Right stores grow backwards from ea, excluding ea itself.
  const unsigned n = Left ? 16 - (ea & 15) : ea & 15;
  if constexpr (Left) {
    if (n == 16) {
      const auto v = vrev64q_u8(vld1q_u8(src));
      reinterpret_cast<volatile StoreSlot<uint8x16_t>*>(dst)->value = vextq_u8(v, v, 8);
      return;
    }
    src += 16;
  }
  if (n & 8) StoreChunk<Left, uint64_t>(dst, src);
  if (n & 4) StoreChunk<Left, uint32_t>(dst, src);
  if (n & 2) StoreChunk<Left, uint16_t>(dst, src);
  if (n & 1) StoreChunk<Left, uint8_t>(dst, src);
}

template <bool Arithmetic>
inline void ShiftRight(uint8_t* dst, const uint8_t* src, const uint8_t* control) {
  // Read both operands before writing. The guest can reuse either as dst.
  const auto a = vld1q_u8(src);
  const auto n = vandq_u32(vreinterpretq_u32_u8(vld1q_u8(control)), vdupq_n_u32(31));
  const auto neg = vnegq_s32(vreinterpretq_s32_u32(n));
  if constexpr (Arithmetic)
    vst1q_u8(dst, vreinterpretq_u8_s32(vshlq_s32(vreinterpretq_s32_u8(a), neg)));
  else
    vst1q_u8(dst, vreinterpretq_u8_u32(vshlq_u32(vreinterpretq_u32_u8(a), neg)));
}

inline void UnpackColor(uint8_t* dst, const uint8_t* src) {
  constexpr uint8x16_t map = {3,255,255,255, 0,255,255,255, 1,255,255,255, 2,255,255,255};
  const auto bytes = vqtbl1q_u8(vld1q_u8(src), map);
  const auto bits = vorrq_u32(vreinterpretq_u32_u8(bytes), vdupq_n_u32(0x3F800000));
  vst1q_u8(dst, vreinterpretq_u8_u32(bits));
}

// D3D color channels are the low bytes of float bit patterns in the
// interval [0x40400000, 0x404000ff]. Ordered compares send NaNs to 3.
inline uint32_t PackColor(uint32_t* scratch, const float* src) {
  const auto x = vld1q_f32(src);
  const auto lo = vdupq_n_f32(3.0f);
  const auto hi = vreinterpretq_f32_u32(vdupq_n_u32(0x404000FF));
  const auto clamped = vbslq_f32(vcgeq_f32(x, lo), vbslq_f32(vcgtq_f32(x, hi), hi, x), lo);
  vst1q_u32(scratch, vreinterpretq_u32_f32(clamped));
  constexpr uint8x8_t map = {4, 8, 12, 0, 255, 255, 255, 255};
  return vget_lane_u32(vreinterpret_u32_u8(vqtbl1_u8(vreinterpretq_u8_f32(clamped), map)), 0);
}

// Guest XYZW lives in host lanes 3..0. Keep unordered inputs unchanged
// as in ReXGlue's ordered ternaries. The four bit fields do not overlap.
inline uint32_t Pack2101010(const float* src, uint32_t& tmp, float min10,
                            float max10, float min2, float max2) {
  const auto x = vld1q_f32(src);
  const auto lo = vsetq_lane_f32(min2, vdupq_n_f32(min10), 0);
  const auto hi = vsetq_lane_f32(max2, vdupq_n_f32(max10), 0);
  const auto clamped = vbslq_f32(vcltq_f32(x, lo), lo, vbslq_f32(vcgtq_f32(x, hi), hi, x));
  const auto bits = vreinterpretq_u32_f32(clamped);
  tmp = vgetq_lane_u32(bits, 0);
  constexpr uint32x4_t mask = {3, 1023, 1023, 1023};
  constexpr int32x4_t shift = {30, 20, 10, 0};
  return vaddvq_u32(vshlq_u32(vandq_u32(bits, mask), shift));
}

// Match ReXGlue's bit operations exactly, including its treatment of
// exponent 31, signed zeros, overflow and truncated subnormal results.
// Preserve the final scratch values in case later generated code uses them.
template <unsigned N>
inline void UnpackHalf(uint32_t* dst, const uint16_t* src, uint32_t& tmp, uint32_t& lane) {
  static_assert(N == 2 || N == 4);
  const auto h = vmovl_u16(vld1_u16(src));
  const auto mag = vandq_u32(h, vdupq_n_u32(0x7fff));
  const auto sign = vshlq_n_u32(vandq_u32(h, vdupq_n_u32(0x8000)), 16);
  const auto nonzero = vcgeq_u32(mag, vdupq_n_u32(0x400));
  const auto bits = vshlq_n_u32(vaddq_u32(mag, vdupq_n_u32(0x1c000)), 13);
  const auto result = vorrq_u32(sign, vandq_u32(bits, nonzero));
  tmp = vgetq_lane_u32(h, 0);
  lane = vgetq_lane_u32(result, 0);
  if constexpr (N == 4) {
    vst1q_u32(dst, result);
  } else {
    constexpr uint32x2_t pad = {0x3F800000, 0};
    vst1q_u32(dst, vcombine_u32(pad, vget_low_u32(result)));
  }
}

template <unsigned N>
inline void PackHalf(uint16_t* dst, const uint32_t* src, uint32_t& tmp, uint8_t& lane) {
  static_assert(N == 2 || N == 4);
  const auto x = vld1q_u32(src);
  const auto mag = vandq_u32(x, vdupq_n_u32(0x7fffffff));
  const auto overflow = vcgtq_u32(mag, vdupq_n_u32(0x477fe000));  // > 65504 or NaN
  const auto exp = vshrq_n_u32(mag, 23);
  const auto frac = vandq_u32(vshrq_n_u32(mag, 13), vdupq_n_u32(1023));
  const auto normal = vsubq_u32(vshrq_n_u32(mag, 13), vdupq_n_u32(112u << 10));
  const auto shifts = vreinterpretq_s32_u32(vsubq_u32(exp, vdupq_n_u32(113)));
  const auto small = vshlq_u32(vorrq_u32(frac, vdupq_n_u32(1024)), shifts);
  const auto bits = vbslq_u32(vcgtq_u32(exp, vdupq_n_u32(112)), normal, small);
  const auto sign = vshrq_n_u32(vandq_u32(x, vdupq_n_u32(0x80000000)), 16);
  const auto result = vmovn_u32(vorrq_u32(sign, vbslq_u32(overflow, vdupq_n_u32(0x7fff), bits)));
  const uint32_t last = vgetq_lane_u32(mag, 4 - N);
  lane = last > 0x477fe000 ? 255 : last >> 23;
  tmp = (last & 0xffff0000) | (lane == 255 ? 0 : ((last >> 13) & 1023));
  if constexpr (N == 4) {
    vst1_u16(dst, result);
  } else {
    const auto pair = vget_lane_u32(vreinterpret_u32_u16(result), 1);
    __builtin_memcpy(dst, &pair, sizeof(pair));
  }
}

// stvehx/stvewx use a reversed guest lane number, with host byte order
// within each lane. Keep the existing REX_STORE for the endian conversion.
template <unsigned Width>
inline auto Lane(const uint8_t* src, uint32_t ea) {
  static_assert(Width == 2 || Width == 4);
  const auto offset = vdupq_n_u8((~ea) & (16 - Width));
  const auto bytes = vqtbl1q_u8(vld1q_u8(src), vaddq_u8(kIndices, offset));
  if constexpr (Width == 4)
    return vgetq_lane_u32(vreinterpretq_u32_u8(bytes), 0);
  else
    return vgetq_lane_u16(vreinterpretq_u16_u8(bytes), 0);
}

template <bool Left>
inline V ShiftBytes(V a, V control) {
  // Out-of-range indices, including wrapped negative offsets, return zero.
  const auto n = vdupq_n_u8((vgetq_lane_u8(Bytes(control), 0) >> 3) & 15);
  return Pack(vqtbl1q_u8(Bytes(a), Left ? vsubq_u8(kIndices, n) : vaddq_u8(kIndices, n)));
}

template <bool Left>
inline V ShiftHalfwords(V a, V control) {
  // NEON takes only the low signed byte. Clamp first to keep large counts zero.
  const auto n = vreinterpretq_s16_u16(vminq_u16(std::bit_cast<uint16x8_t>(control), vdupq_n_u16(16)));
  return Pack(vshlq_u16(std::bit_cast<uint16x8_t>(a), Left ? n : vnegq_s16(n)));
}

inline V Average8(V a, V b) {
  return Pack(vrhaddq_s8(std::bit_cast<int8x16_t>(a), std::bit_cast<int8x16_t>(b)));
}
inline V Average16(V a, V b) {
  return Pack(vrhaddq_s16(std::bit_cast<int16x8_t>(a), std::bit_cast<int16x8_t>(b)));
}
inline V Average32(V a, V b) {
  return Pack(vrhaddq_s32(std::bit_cast<int32x4_t>(a), std::bit_cast<int32x4_t>(b)));
}
inline V Greater8(V a, V b) { return Pack(vcgtq_u8(Bytes(a), Bytes(b))); }
inline V Greater16(V a, V b) {
  return Pack(vcgtq_u16(std::bit_cast<uint16x8_t>(a), std::bit_cast<uint16x8_t>(b)));
}

}  // namespace wtno::vmx
