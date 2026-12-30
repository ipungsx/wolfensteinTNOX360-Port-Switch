"""Check XMA packet packing against independent MSB-first bit extraction."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

sdk = Path(os.getenv("REXSDK_DIR", "sdk"))
decoder = (sdk / "src/audio/xma_context.cpp").read_text()
start = decoder.index("static bool CopySingleXmaFrame(")
helper = decoder[start:decoder.index("void XmaContext::Decode(", start)]
source = r"""
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
constexpr unsigned AV_INPUT_BUFFER_PADDING_SIZE = 64;
""" + helper + r"""
int main() {
  std::mt19937 rng(57);
  std::array<uint8_t,2048> packet;
  for(auto& b:packet) b=rng();
  constexpr unsigned total=2048*8;
  unsigned tested=0;
  auto check=[&](uint32_t off, uint32_t bits, unsigned capacity=4096) {
    std::array<uint8_t,4098> out, ref;
    out.fill(0xa5);
    ref.fill(0xa5);
    bool got=CopySingleXmaFrame(packet.data(),total,off,bits,out.data()+1,capacity);
    const uint64_t bytes=(uint64_t(off%8)+bits+7)/8;
    bool valid=bits && uint64_t(off)+bits<=total && bytes+64<=capacity;
    assert(got==valid);
    if(valid) {
      std::fill_n(ref.data()+1,bytes+64,0);
      for(unsigned j=0;j<bits;++j) {
        unsigned pos=off+j;
        unsigned bit=(packet[pos/8]>>(7-pos%8))&1;
        ref[1+(off%8+j)/8] |= bit << (7-pos%8);
      }
    }
    assert(out==ref);
    ++tested;
  };
  for(unsigned i=0;i<8;++i) {
    for(unsigned n=0;n<=1024;++n) {
      check(32+i,n);
      check(total-1024+i,n);
    }
    check(32+i,total-32-i);
    check(32+i,total-31-i);
    check(32+i,64,71);
    check(32+i,64,72);
  }
  for(unsigned i=0;i<8192;++i) check(32+rng()%(total-32),1+rng()%total);
  check(0xffffffff, 32);
  check(total, 1);
  check(32, 0xffffffff);
  printf("PASS: %u XMA bit windows, split rejection, padding and bounds\n",tested);
}
"""
with tempfile.TemporaryDirectory() as folder:
    binary = Path(folder) / "packet"
    subprocess.run([os.getenv("CXX", "g++"), "-std=c++20", "-O3",
                    *shlex.split(os.getenv("TEST_CXXFLAGS", "")), "-x", "c++", "-", "-o", binary],
                   input=source, text=True, check=True)
    subprocess.run([*shlex.split(os.getenv("TEST_RUNNER", "")), binary], check=True)
