"""Host differential test for big-endian voice mixing, including aliased buffers."""
import os
from pathlib import Path
import subprocess
import tempfile

cpu = Path("wtno/src/wtno_cpu.cpp").read_text()
helpers = cpu[cpu.index("inline float LoadBeF32"):cpu.index("inline float SvfStep")]
mixer = cpu[cpu.index('extern "C" REX_FUNC(sub_82F60D98)'):cpu.index("// Native ARM64 NEON XAudio2 diagonal")]
source = r"""
#include <bit>
#include <cmath>
#include <cstring>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>
struct Ctx { struct {uint32_t u32=0;} r3; };
#define REX_LOAD_U32(p) std::bit_cast<uint32_t>(LoadBeF32(base, p))
#define REX_FUNC(name) void name(Ctx& ctx, uint8_t* base)
void __imp__sub_82F60D98(Ctx&,uint8_t*) { assert(false); }
""" + helpers + mixer + r"""
int main(){
  std::mt19937 rng(332);
  Ctx ctx;
  unsigned tests=0;
  for(unsigned inputs=1;inputs<=8;inputs++) for(unsigned outputs=1;outputs<=8;outputs++)
  for(unsigned flags=0;flags<8;flags++) for(unsigned frames:{0,1,3,4,7,64,128,255}){
    std::vector<uint8_t> actual(32768);
    auto* base=actual.data();
    for(unsigned i=0;i<actual.size();i+=4)
      StoreBeF32(base,i,std::uniform_real_distribution<float>(-1,1)(rng));
    const uint32_t dst=(flags&4)?2048:16384;
    auto set=[&](unsigned p,uint32_t v){ StoreBeF32(base,p,std::bit_cast<float>(v)); };
    set(0,2048); set(4,dst); set(8,128); set(12,(flags&1)?512:0);
    set(20,inputs*frames); set(24,inputs); set(28,outputs); set(32,flags&2); set(36,0);
    auto expected=actual;
    auto* ref=expected.data();
    for(unsigned f=0;f<frames;++f){
      float samples[8];
      for(unsigned i=0;i<inputs;++i) samples[i]=LoadBeF32(ref,2048+4*(f*inputs+i));
      for(unsigned o=0;o<outputs;++o){
        float sum=0;
        for(unsigned i=0;i<inputs;++i){
          unsigned off=4*(o*inputs+i);
          float g=LoadBeF32(ref,128+off);
          if(flags&1) g=std::fmaf(LoadBeF32(ref,512+off),float(f),g);
          if(i==0){ volatile float product=g*samples[i]; sum=product; }
          else sum=std::fmaf(samples[i],g,sum);
        }
        unsigned addr=dst+4*(f*outputs+o);
        if(flags&2) sum+=LoadBeF32(ref,addr);
        StoreBeF32(ref,addr,sum);
      }
    }
    sub_82F60D98(ctx,base);
    assert(actual==expected);
    ++tests;
  }
  printf("PASS: %u bit-exact voice matrices\n",tests);
}
"""
with tempfile.TemporaryDirectory() as folder:
    binary = Path(folder) / "mix"
    subprocess.run([os.getenv("CXX", "c++"), "-std=c++23", "-O3", "-march=native",
                    "-Wall", "-x", "c++", "-", "-o", binary], input=source, text=True, check=True)
    subprocess.run([binary], check=True)
