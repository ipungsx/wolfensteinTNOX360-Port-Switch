"""Compile ReXGlue vertex statements and their optimized forms together on AArch64."""
from collections import Counter
from pathlib import Path
import os
import shlex
import subprocess
from tempfile import TemporaryDirectory

from guest_fastpaths import optimize
from guest_workers import color_lines, compress_lines, expand_lines, packed_lines


def emit(lines, alias=False):
    return ("\t" + "\n\t".join(lines).replace("SRC", "ctx.v3").replace("DST", "ctx.v3" if alias else "v25") +
            "\n").encode()


cases = [(emit(color_lines()), "pack_color")]
for n in (2, 4):
    for alias in (False, True):
        cases.append((emit(expand_lines(n), alias), "unpack_half"))
    for off in range(0, 9-n, 2):
        cases.append((emit(compress_lines(n, off)), "pack_half"))
        aliased = emit(compress_lines(n, off), True)
        assert optimize(aliased, Counter()) == aliased
cases.append((emit(packed_lines()), "pack_2101010"))

source = r"""
#include "wtno_guest_neon.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <random>
constexpr float kPack2101010_Min10 = std::bit_cast<float>(0x403FFE01u);
constexpr float kPack2101010_Max10 = std::bit_cast<float>(0x404001FFu);
constexpr float kPack2101010_Min2 = std::bit_cast<float>(0x40400000u);
constexpr float kPack2101010_Max2 = std::bit_cast<float>(0x40400003u);
union V {
  uint32_t u32[4]; uint16_t u16[8]; uint8_t u8[16]; float f32[4];
};
union R { uint64_t u64; uint32_t u32; uint16_t u16; float f32; };
struct State { V v3, v25, vTemp; R temp; };
using Fn=void (*)(State&);
struct Pair {Fn ref, opt;};
"""
pairs = []
for i, (raw, key) in enumerate(cases):
    counters = Counter()
    fast = optimize(raw, counters)
    assert counters[key] == 1 and fast == optimize(fast, Counter())
    assert fast.replace(b"\n", b"\r\n") == optimize(raw.replace(b"\n", b"\r\n"), Counter())
    bad = raw.replace(b"ctx.v3", b"ctx.v4", 1)
    # A changed source must never be folded into a four-lane operation.
    bad_out = optimize(bad, Counter())
    assert all(name not in bad_out for name in (b"Half<4>", b"PackColor", b"::Pack2101010"))
    for prefix, text in (("ref", raw), ("opt", fast)):
        source += f'extern "C" __attribute__((noinline,noipa)) void {prefix}{i}(State& ctx) {{\n'
        source += "  auto& temp=ctx.temp; auto& vTemp=ctx.vTemp; auto& v25=ctx.v25;\n"
        source += text.decode() + "}\n"
    pairs.append(f"{{ref{i},opt{i}}}")

source += r"""
Pair pairs[] = {""" + ",".join(pairs) + r"""};
int main(int argc, char** argv) {
  if (argc == 2) {
    State a{};
    const unsigned which = unsigned(atoi(argv[1]));
    for (unsigned i=0;i<4;i++) a.v3.u32[i]=0x40400003u+i;
    (which&1 ? pairs[which/2].opt : pairs[which/2].ref)(a);
    uint32_t sum=0;
    for (unsigned char c:std::bit_cast<std::array<unsigned char,sizeof(State)>>(a)) sum=sum*33+c;
    printf("%08x", sum);
    return 0;
  }
  std::mt19937 rng(590);
  constexpr uint32_t edge[] = {0,0x80000000,1,0x7f800000,0xff800000,0xffcabcde,0x7f800001,
    0x477fdfff,0x477fe000,0x477fe001,0xc77fe001,0x38800000,0x387fffff,0x33800000,0x33000000};
  unsigned checks=0;
  for(unsigned mode=0;mode<2;++mode) {
    uint64_t fpcr=mode<<24;
    asm volatile("msr fpcr, %0"::"r"(fpcr):"memory");
    for(unsigned k=0;k<131072;++k) {
      State a{};
      a.temp.u64=UINT64_MAX;
      for(unsigned i=0;i<4;i++) {
        a.v3.u32[i]=rng();a.v25.u32[i]=rng();a.vTemp.u32[i]=rng();
        if(k<65536) a.v3.u16[i]=uint16_t(k+i);
        else if(k<65536+256) a.v3.u32[i]=0x40400000+((k+i)&255);
        else if(k<66560) a.v3.u32[i]=edge[(k+i)%std::size(edge)];
        else if(k<68608) a.v3.u32[i]=0x403ffc00+((k+i)&2047);
      }
      for(auto pair:pairs) {
        State slow=a,fast=a;
        pair.ref(slow); pair.opt(fast);
        assert(!std::memcmp(&slow,&fast,sizeof(State)));
        ++checks;
      }
    }
  }
  printf("PASS: %u AArch64 vertex comparisons including scratch and untouched lanes\n",checks);
}
"""


def build(binary):
    compiler = os.getenv("CXX", "aarch64-linux-gnu-g++")
    flags = shlex.split(os.getenv("TEST_CXXFLAGS", "-static -mcpu=cortex-a57"))
    subprocess.run([compiler, "-std=c++23", "-O3", "-Iwtno/src", *flags, "-x", "c++", "-", "-o", binary],
                   input=source, text=True, check=True)


if __name__ == "__main__":
    with TemporaryDirectory() as folder:
        binary = Path(folder)/"vertex"
        build(binary)
        runner = shlex.split(os.getenv("TEST_RUNNER", "qemu-aarch64 -cpu cortex-a57"))
        subprocess.run([*runner, binary], check=True)
