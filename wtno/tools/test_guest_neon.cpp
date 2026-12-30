// AArch64 differential test against the pinned SDK. Use a test binary with assertions enabled.
#include <rex/ppc/intrinsics.h>
#include "wtno_guest_neon.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <type_traits>

using wtno::vmx::V;
static unsigned checked = 0;
static unsigned scalars = 0;
static void scalar(uint32_t actual, uint32_t expected, const char* what) {
  if (actual != expected) {
    std::fprintf(stderr, "Mismatch in %s: %08x vs %08x\n", what, actual, expected);
    std::abort();
  }
  ++scalars;
}
static void verify(V fast, V reference, const char* what) {
  if (std::memcmp(&fast, &reference, sizeof(fast))) {
    std::fprintf(stderr, "Mismatch in %s at check %u\n", what, checked);
    std::abort();
  }
  ++checked;
}

int main() {
  using namespace wtno::vmx;
  for (uint32_t ea : {0u, 0x7FBFFFFFu, 0x80000000u, 0x9FFFFFFFu})
    scalar(DirectVectorStore(ea), 1, "guest RAM");
  for (uint32_t ea : {0x7FC00000u, 0x7FFFFFFFu, 0xA0000000u, 0xFFFFFFFFu})
    scalar(DirectVectorStore(ea), 0, "byte fallback");
  auto test_cas = []<typename T>(T initial) {
    T word = initial;
    const auto reservation = static_cast<std::make_signed_t<T>>(initial);
    if (!StoreConditional(&word, reservation, T(17)) || word != 17 ||
        StoreConditional(&word, reservation, T(23)) || word != 17 ||
        static_cast<T>(reservation) != initial) std::abort();
  };
  test_cas(uint32_t(0xff0112abu));
  test_cas(uint64_t(0xf00112345678abcdull));
  std::mt19937 random(0x360);
  auto vec = [&]() {
    std::array<uint32_t, 4> words;
    for (auto& w : words) w = random();
    return std::bit_cast<V>(words);
  };
  for (unsigned k = 0; k < 65536; ++k) {
    const V a = vec(), b = vec();
    const V c = k < 256 ? simde_mm_set1_epi8(static_cast<int8_t>(k)) : vec();
    const V count = simde_mm_set1_epi16(static_cast<int16_t>(k));
    verify(Reverse(a), simde_mm_shuffle_epi8(a, simde_mm_loadu_si128(
        reinterpret_cast<const V*>(VectorMaskL))), "reverse");
    verify(Permute(a,b,c), rex::ppc::simde_mm_perm_epi8_(a,b,c), "permute");
    verify(PermuteOne(a,c), rex::ppc::simde_mm_perm_epi8_(a,a,c), "single table");
    const auto fp = simde_mm_castsi128_ps(a);
    verify(ToSigned(fp), rex::ppc::simde_mm_vctsxs(fp), "vctsxs");
    verify(ToUnsigned(fp), rex::ppc::simde_mm_vctuxs(fp), "vctuxs");
    const auto mask_at = [k](const uint8_t* table) {
      return simde_mm_loadu_si128(reinterpret_cast<const V*>(table + (k & 15) * 16));
    };
    verify(Partial<true>(a,k), simde_mm_shuffle_epi8(a,mask_at(VectorMaskL)), "lvlx");
    verify(Partial<false>(a,k), simde_mm_shuffle_epi8(a,mask_at(VectorMaskR)), "lvrx");
    verify(ShiftBitsLeft(a,c), rex::ppc::simde_mm_vsl(a,c), "vsl");
    verify(ShiftBytes<true>(a,c), rex::ppc::simde_mm_vslo(a,c), "vslo");
    verify(ShiftBytes<false>(a,c), rex::ppc::simde_mm_vsro(a,c), "vsro");
    verify(ShiftHalfwords<true>(a,count), rex::ppc::simde_mm_sllv_epi16(a,count), "sllv");
    verify(ShiftHalfwords<false>(a,count), rex::ppc::simde_mm_srlv_epi16(a,count), "srlv");
    verify(Average8(a,b), rex::ppc::simde_mm_avg_epi8(a,b), "average8");
    verify(Average16(a,b), rex::ppc::simde_mm_avg_epi16(a,b), "average16");
    verify(Average32(a,b), rex::ppc::simde_mm_avg_epi32(a,b), "average32");
    verify(Greater8(a,b), rex::ppc::simde_mm_cmpgt_epu8(a,b), "greater8");
    verify(Greater16(a,b), rex::ppc::simde_mm_cmpgt_epu16(a,b), "greater16");
    using Words = std::array<uint32_t, 4>;
    using Bytes16 = std::array<uint8_t, 16>;
    auto src = std::bit_cast<Bytes16>(a);
    auto ctrl = std::bit_cast<Bytes16>(c);
    const auto words = std::bit_cast<Words>(a);
    const auto halves = std::bit_cast<std::array<uint16_t, 8>>(a);
    Words logical, arithmetic, color;
    for (unsigned i = 0; i < 4; ++i) {
      unsigned n = ctrl[i * 4] & 31;
      logical[i] = words[i] >> n;
      arithmetic[i] = static_cast<int32_t>(words[i]) >> n;
      color[i] = 0x3F800000u | src[(i + 3) % 4];
    }
    Bytes16 result;
    UnpackColor(result.data(), src.data());
    verify(std::bit_cast<V>(result), std::bit_cast<V>(color), "vupkd3d128");
    scalar(Lane<4>(src.data(), k), words[3 - ((k & 15) >> 2)], "stvewx");
    scalar(Lane<2>(src.data(), k), halves[7 - ((k & 15) >> 1)], "stvehx");
    scalar(std::bit_cast<uint32_t>(LoadBEFloat(src.data())), __builtin_bswap32(words[0]), "lfs");
    const unsigned offset = k & 15;
    // Prefix and suffix sentinels detect writes past either endpoint.
    for (unsigned op = 0; op < 3; ++op) {
      alignas(16) std::array<uint8_t, 48> mem;
      mem.fill(0xA5);
      auto ref = mem;
      const unsigned p = 16 + offset;
      if (op == 0) {
        for (unsigned i = 0; i < 16-offset; ++i) ref[p+i] = src[15-i];
        StorePartial<true>(mem.data()+p, k, src.data());
      } else if (op == 1) {
        for (unsigned i = 0; i < offset; ++i) ref[p-i-1] = src[i];
        StorePartial<false>(mem.data()+p, k, src.data());
      } else {
        const auto swapped = __builtin_bswap32(words[0]);
        std::memcpy(ref.data()+p, &swapped, 4);
        StoreBEFloat(mem.data()+p, std::bit_cast<float>(words[0]));
      }
      scalar(mem == ref, 1, op == 0 ? "stvlx" : op == 1 ? "stvrx" : "stfs");
    }
    // Check aliasing with each input.
    auto copy = src;
    ShiftRight<false>(copy.data(), copy.data(), ctrl.data());
    verify(std::bit_cast<V>(copy), std::bit_cast<V>(logical), "vsrw");
    ShiftRight<true>(ctrl.data(), src.data(), ctrl.data());
    verify(std::bit_cast<V>(ctrl), std::bit_cast<V>(arithmetic), "vsraw");
  }
  for (uint32_t bits : {0u, 0x80000000u, 1u, 0x7f800000u, 0xff800000u, 0x7fc01234u, 0x7f801234u}) {
    uint32_t raw = __builtin_bswap32(bits);
    scalar(std::bit_cast<uint32_t>(LoadBEFloat(&raw)), bits, "lfs special");
  }
  std::printf("PASS: %u 128-bit and %u scalar comparisons\n", checked, scalars);
}
