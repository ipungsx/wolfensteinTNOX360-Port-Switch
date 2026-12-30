// Integer VMX operations for the Switch recompiled guest. See guest_fastpaths.py.
// Keep the SDK's reversed byte order and all 128 bits, including unused lanes.
#pragma once
#include <arm_neon.h>
#include <bit>
#include <simde/x86/avx2.h>

namespace wtno::vmx {

// Only emitted at empty guest db16cyc instructions. The first short
// burst stays local. Never park a thread for a fixed amount of time.
void YieldIfPolling();
inline void DelayHint() {
  static thread_local unsigned hints = 0;
  if ((++hints & 255) == 0) YieldIfPolling();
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

inline V ShiftBitsLeft(V a, V control) {
  // Carry from the previous host byte. Each destination has its own count.
  const auto x = Bytes(a);
  const auto before = vextq_u8(vdupq_n_u8(0), x, 15);
  const auto n = vreinterpretq_s8_u8(vandq_u8(Bytes(control), vdupq_n_u8(7)));
  return Pack(vorrq_u8(vshlq_u8(x, n), vshlq_u8(before, vsubq_s8(n, vdupq_n_s8(8)))));
}

inline constexpr uint8x16_t kIndices = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};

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
