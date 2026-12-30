// AArch64 differential test against the pinned SDK. Use a test binary with assertions enabled.
#include <rex/ppc/intrinsics.h>
#include "wtno_guest_neon.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

using wtno::vmx::V;
static unsigned checked = 0;
static void verify(V fast, V reference, const char* what) {
  if (std::memcmp(&fast, &reference, sizeof(fast))) {
    std::fprintf(stderr, "Mismatch in %s at check %u\n", what, checked);
    std::abort();
  }
  ++checked;
}

int main() {
  using namespace wtno::vmx;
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
  }
  std::printf("PASS: %u 128-bit comparisons\n", checked);
}
