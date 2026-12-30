"""Exercise the SDK draw helpers after applying the WTNO patch series."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

sdk = Path(os.getenv("REXSDK_DIR", "sdk"))


def part(src, start, end):
    i = src.index(start)
    return src[i:src.index(end, i)]


def draw_helpers(root):
    draw = (root / "src/x360/deko/dibujos.cpp").read_text()
    xenos = (sdk / "include/rex/graphics/xenos.h").read_text()
    return r"""
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>
#include <sys/mman.h>
#include <unistd.h>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif
#ifdef NDEBUG
#error "This test requires assertions"
#endif
namespace rex { using std::byteswap; inline uint32_t byte_swap(uint32_t x){return byteswap(x);} }
namespace xenos {
""" + part(xenos, "enum class Endian :", "enum class Endian128") + part(
        xenos, "inline uint32_t GpuSwap(", "inline float GpuSwap(") + r"""
}
using DkGpuAddr = uint64_t;
struct Command {
  uint32_t pos, bytes;
  bool operator==(const Command&) const = default;
};
struct Capture {
  const uint32_t* src;
  std::vector<Command> calls;
};
using DkCmdBuf = Capture*;
void dkCmdBufPushConstants(DkCmdBuf cmd,DkGpuAddr addr,uint32_t size,
                           uint32_t pos,uint32_t bytes,const uint32_t* data) {
  assert(addr==12 && size==4096 && pos+bytes<=size && data==cmd->src+pos/4);
  cmd->calls.push_back({pos,bytes});
}
""" + part(draw, "uint32_t EmpujarDiferencias(", "// The per-fetch cache") + part(
        draw, "template <bool kEscribir>\nvoid IndicesDe16", "// The Xbox 360 vertex format")


cases = r"""
static unsigned cases = 0;
void check_indices(const uint8_t* data, unsigned n, bool wide, xenos::Endian order,
                   bool restart, uint32_t marker, uint32_t bias) {
  constexpr uint32_t mask = 0xFFFFFF;
  uint32_t mn=UINT32_MAX, mx=0, lo=0, hi=0;
  std::vector<uint32_t> expected(n+2, 0xBADF00D), out(expected);
  for (unsigned i=0;i<n;++i) {
    uint32_t word=0;
    const auto* p=data+(wide ? i*4 : (i&~1u)*2);
    unsigned bytes=(!wide && (i+1==n) && !(i&1) && (uintptr_t(p)&4095)>4092) ? 2 : 4;
    std::memcpy(&word,p,bytes);
    word=xenos::GpuSwap(word,order);
    uint32_t v=wide ? word&mask : (word>>(16*(i&1)))&0xffff;
    if(restart && v==marker) {
      expected[i+1]=UINT32_MAX;
    } else {
      v=(v+bias)&mask;
      mn=std::min(mn,v);
      mx=std::max(mx,v);
      expected[i+1]=v;
    }
  }
  IndicesDe32<false>(data,n,wide,order,restart,marker,bias,nullptr,lo,hi);
  assert(lo==mn && hi==mx);
  IndicesDe32<true>(data,n,wide,order,restart,marker,bias,out.data()+1,lo,hi);
  assert(lo==mn && hi==mx && out==expected);
  std::fill(out.begin()+1,out.end()-1,0xBADF00D);
  IndicesDe32<true,false>(data,n,wide,order,restart,marker,bias,out.data()+1,lo,hi);
  assert(out==expected);
  if(!wide && unsigned(order)<2 && !restart && !bias) {
    std::vector<uint16_t> small(n+2,0xABCD);
    SubirIndices16(data,n,small.data()+1,order==xenos::Endian::k8in16);
    assert(small.front()==0xABCD && small.back()==0xABCD);
    for(unsigned i=0;i<n;++i) assert(small[i+1]==expected[i+1]);
  }
  ++cases;
}

int main() {
  std::mt19937 rng(58);
  const size_t page=sysconf(_SC_PAGESIZE);
  auto* mem=(uint8_t*)mmap(nullptr,2*page,PROT_READ|PROT_WRITE,MAP_ANONYMOUS|MAP_PRIVATE,-1,0);
  assert(mem!=MAP_FAILED && mprotect(mem+page,page,PROT_NONE)==0);
  for(unsigned pattern=0;pattern<4;++pattern) {
    for(size_t i=0;i<page;++i)
      mem[i]=pattern==0 ? 0 : pattern==1 ? 255 : pattern==2 && (i/4)%3==1 ? 0 : rng();
    for(unsigned n=0;n<=259;++n) for(bool wide:{false,true})
      for(unsigned mode=0;mode<4;++mode) for(unsigned offset:{0u,2u})
        for(bool restart:{false,true}) for(uint32_t bias:{0u,123u,0xFFFFFEu}) {
          auto* data=mem+page-offset-n*(wide?4:2);
          const uint32_t marker=pattern==1 ? (wide?0xFFFFFF:65535) : 0;
          check_indices(data,n,wide,xenos::Endian(mode),restart,marker,bias);
        }
  }
  munmap(mem,page*2);
  printf("PASS: %u geometry cases, including page edges and restart-only draws\n", cases);
  cases=0;
  for(unsigned trial=0;trial<81920;++trial) {
    std::array<uint32_t,1024> shadow, src;
    for(auto& w:shadow) w=rng();
    src=shadow;
    unsigned begin=trial<65536 ? 0 : rng()%257;
    unsigned end=trial<65536 ? 16 : begin+rng()%(257-begin);
    for(unsigned i=0;i<256;++i) {
      if(trial<65536 ? (trial>>(i%16))&1 : rng()%5<(trial%5))
        src[4*i+(rng()%4)]^=uint32_t(1)<<(rng()%32);
    }
    auto expected=shadow;
    Capture cmd{src.data(),{}};
    std::vector<Command> calls;
    uint32_t changed=0;
    for(unsigned i=begin;i<end;++i) {
      if(!std::memcmp(src.data()+4*i,shadow.data()+4*i,16)) continue;
      if(!calls.empty() && calls.back().pos+calls.back().bytes==16*i) calls.back().bytes+=16;
      else calls.push_back({16*i,16});
      std::memcpy(expected.data()+4*i,src.data()+4*i,16);
      ++changed;
    }
    uint64_t pushes=29;
    auto result=EmpujarDiferencias(&cmd,12,4096,src.data(),shadow.data(),16*begin,16*end,pushes);
    assert(cmd.calls==calls && result==changed && pushes==29+calls.size() && shadow==expected);
    ++cases;
  }
  printf("PASS: %u shader constant ranges with exact push boundaries and contents\n", cases);
}
"""


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder:
        binary=Path(folder)/"draw"
        subprocess.run([os.getenv("CXX","g++"),"-std=c++23","-O3",
                        *shlex.split(os.getenv("TEST_CXXFLAGS","")),"-x","c++","-","-o",binary],
                       input=draw_helpers(sdk)+cases,text=True,check=True)
        subprocess.run([*shlex.split(os.getenv("TEST_RUNNER","")),binary],check=True)
