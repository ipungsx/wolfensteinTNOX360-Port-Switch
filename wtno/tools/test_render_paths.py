"""Host differential tests for the WTNO ring and the patched SDK, run from repo root."""
import os
import shlex
import subprocess
import tempfile
from pathlib import Path

gpu = Path("wtno/src/wtno_gpu.cpp").read_text()
sdk = Path(os.environ.get("REXSDK_DIR", "sdk"))
tex = (sdk / "src/x360/deko/texturas.cpp").read_text()
menu = Path("wtno/src/wtno_menu.cpp").read_text()


def part(src, start, end):
    i = src.index(start)
    return src[i:src.index(end, i)]


reader = part(gpu, "struct Reader {", "bool Compare(")
write = part(gpu, "  void WriteRange(", "  // The guest can see")
expand = part(tex, "static constexpr auto kPacked565", "constexpr uint16_t kSwizzleRRRR")
strips = part(tex, "          struct Tramo {", "          std::array<size_t, 16> offset_mip")
sync = part(menu, "  // Capture the guest engine's true stock defaults", "\n}")
swap = part(gpu, "case xenos::PM4_XE_SWAP:", "case xenos::PM4_INDIRECT_BUFFER:")
assert swap.index("real_draws = frame_.sent_draws") < swap.index("FrameTraceSwap();")
assert "SincronizarInvitado(memory_, gameplay_frame)" in swap
assert "REXCVAR_DEFINE_BOOL(wtno_limit_vt, false," in menu

source = r"""
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <map>
#include <random>
#include <vector>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

#define WTNO_DEKO3D 1
namespace rex::memory {
template<typename T> T load_and_swap(const uint8_t* p) {
  uint32_t v;
  std::memcpy(&v, p, 4);
  return __builtin_bswap32(v);
}
}
""" + reader + expand + r"""
struct Probe {
  std::array<uint32_t, 0x5003> registers_{};
  uint64_t generacion_constantes_vs_=0, generacion_constantes_ps_=0, generacion_fetch_=0;
  unsigned side_effects=0;
  void WriteRegister(uint32_t index, uint32_t value) {
    if (index >= registers_.size()) return;
    if (index < 0x4000 || index >= 0x48c0) ++side_effects;
    else if (registers_[index] != value) {
      if (index < 0x4400) ++generacion_constantes_vs_;
      else if (index < 0x4800) ++generacion_constantes_ps_;
      else ++generacion_fetch_;
    }
    registers_[index] = value;
  }
""" + write + r"""
  bool operator==(const Probe&) const = default;
};

void test_ring() {
  Probe fast, ref;
  std::mt19937 rng(42);
  std::array<uint8_t,4096> buf;
  for (auto& byte : buf) byte = uint8_t(rng());
  for (unsigned run=0;run<10000;++run) {
    constexpr unsigned banks[] = {0x3ff0,0x4000,0x43fc,0x4400,0x47fe,0x4800,0x48b0,0x4900,0x4fff};
    uint32_t index=banks[run%9], n=rng()%257, pos=rng()%768;
    uint32_t mask=run%2 ? 1023u : 0u;
    if (mask && run%3==0) pos=1021;
    Reader packet{buf.data(),mask,pos,pos+n}, old=packet;
    std::vector<uint32_t> output(n+2,0x12345678);
    packet.ReadShader(output.data()+1,n);
    for (unsigned i=0;i<n;++i) assert(output[1+i]==old.Read());
    assert(packet.pos==old.pos && output.front()==0x12345678 && output.back()==0x12345678);
    unsigned changed=0;
    for (unsigned i=0;i<n;++i) if (i%3==0) {
      output[1+i]^=1; ++changed;
    }
    if (pos+n<=1024)
      assert(Reader::CopyWords<true>(output.data()+1,buf.data()+pos*4,n)==changed);
    for (unsigned repeat=0; repeat<2; ++repeat) {
      Reader a{buf.data(),mask,pos,pos+n}, b=a;
      fast.WriteRange(index,n,a);
      for (unsigned i=0;i<n;++i) ref.WriteRegister(index+i,b.Read());
      assert(a.pos==b.pos && fast==ref);
    }
  }
}

void test_strips() {
  const uint32_t tile_by=16, tile_bx=63, bloques_y=125;
  const uint32_t n_filas=8, n_cols=1, formato=4;
  struct {unsigned bytes=2, bloque=1;} tf;
  struct {unsigned ancho=63;} img_bandas;
  for(unsigned mask=0;mask<256;++mask) {
    bool sucias[8];
    for(unsigned i=0;i<8;++i) sucias[i]=(mask>>i)&1;
""" + strips + r"""
    std::array<unsigned,125> covered{};
    size_t end=0;
    for(const auto& t:tramos) {
      assert(t.x0==0 && t.x1==63 && t.offset_subida%256==0 && t.offset_subida>=end);
      assert(t.bytes_host_tramo==(t.y1-t.y0)*63*8 && t.fila_host==63*8);
      assert(t.bytes_guest*4==t.bytes_host_tramo);
      for(unsigned y=t.y0;y<t.y1;++y) ++covered.at(y);
      end=t.offset_subida+t.bytes_host_tramo;
    }
    assert(end<=total_subida);
    for(unsigned y=0;y<125;++y) assert(covered[y]==unsigned(sucias[y/16]));
    if(mask==255) assert(tramos.size()==1);
  }
}

void test_colors() {
  std::vector<uint8_t> in(65536*2+1), out(65536*8+2, 0xaa);
  for (unsigned i=0;i<65536;++i) {
    uint16_t p=i;
    std::memcpy(in.data()+1+i*2,&p,2);
  }
  for(bool swap:{false,true}) {
    if(swap) Expandir565<true>(in.data()+1,out.data()+1,65536);
    else Expandir565<false>(in.data()+1,out.data()+1,65536);
    auto lut5=[](unsigned i){return (i*33*65535+1023)/1024;};
    auto lut6=[](unsigned i){return (i*65*65535+2048)/4096;};
    for (unsigned i=0;i<65536;++i) {
      unsigned p=swap?__builtin_bswap16(i):i;
      uint16_t c[4];
      std::memcpy(c,out.data()+1+i*8,8);
      assert(c[0]==lut5(p&31) && c[1]==lut6((p>>5)&63) && c[2]==lut5(p>>11) && c[3]==65535);
    }
    assert(out.front()==0xaa && out.back()==0xaa);
    for (unsigned w=1; w<=65; ++w) {
      // Packed origin, nontrivial pitch, odd source address and all tail sizes.
      const uint64_t offset=3, pitch=160, h=5, ox=7, oy=2;
      const uint64_t extent=offset+(oy+h-1)*pitch+(ox+w)*2;
      std::vector<uint8_t> dst(w*h*8+16,0xcc);
      auto upload=[&](uint64_t limit) {
        return SubirMip565(in.data(),limit,offset,pitch,ox,oy,w,h,swap,dst.data()+8);
      };
      assert(!upload(extent-1) && !upload(0));
      assert(!SubirMip565(in.data(),extent,offset,0,ox,oy,w,h,swap,dst.data()+8));
      assert(std::all_of(dst.begin(),dst.end(),[](uint8_t b){ return b==0xcc; }));
      assert(upload(extent));
      for (unsigned y=0; y<h; ++y) {
        size_t index=(offset-1+(y+oy)*pitch)/2+ox;
        assert(!std::memcmp(dst.data()+8+y*w*8,out.data()+1+index*8,w*8));
      }
      for(unsigned i=0;i<8;++i) assert(dst[i]==0xcc && dst[dst.size()-1-i]==0xcc);
    }
  }
}

#define REXCVAR_GET(name) name
#define REXLOG_INFO(...) ((void)0)
void test_profile() {
  std::map<unsigned,int> mem;
  mem[0x834C8E80u] = 16; mem[0x834D4F00u] = 64; mem[0x834D54A0u] = 2; mem[0x835161B8u] = 4;
  auto LeerCVar=[](auto& m,unsigned a){return m.count(a)?m.at(a):0;};
  auto EscribirCVar=[](auto& m,unsigned a,int v){m[a]=v;};
  auto EscribirCVarFloat=[](auto& m,unsigned a,float v){int bits; std::memcpy(&bits,&v,4); m[a]=bits;};
  auto EscribirCVarConFlag=[&](auto& m,unsigned base,int v){
    if(!m.count(base+0x20u)||m[base+0x20u]!=v){
      m[base+0x20u]=v; EscribirCVarFloat(m,base+0x24u,float(v)); m[base+0x34u]|=0x20000;
    }
  };
  int wtno_vt_max_ppf=1, wtno_max_voces=24, wtno_job_threads=2;
  bool wtno_audio_reverb=false, wtno_limit_vt=false;
  auto run=[&](bool en_escena_3d) {
""" + sync + r"""
  };
  // Boot/menu/loading: never clobber stock values!
  run(false);
  assert(mem[0x834C8E80u]==16 && mem[0x834D4F00u]==64 && mem[0x834D54A0u]==2 && mem[0x835161B8u]==4);
  assert(mem.count(0x835161CCu)==0);
  // Enter 3D gameplay (wtno_limit_vt=false): apply jobs_numThreads=2 with CVAR_MODIFIED, voces=24, reverb=0, keep vt_maxPPF=16.
  run(true);
  assert(mem[0x834C8E80u]==16 && mem[0x834D4F00u]==24 && mem[0x834D54A0u]==0 && mem[0x835161B8u]==2);
  assert((mem[0x835161CCu]&0x20000)!=0);
  // Toggle wtno_limit_vt=true in 3D gameplay.
  wtno_limit_vt=true;
  run(true);
  assert(mem[0x834C8E80u]==1);
  // Exit 3D gameplay back to loading: restore exact captured stock values and signal CVAR_MODIFIED.
  mem[0x835161CCu]=0;
  run(false);
  assert(mem[0x834C8E80u]==16 && mem[0x834D4F00u]==64 && mem[0x834D54A0u]==2 && mem[0x835161B8u]==4);
  assert((mem[0x835161CCu]&0x20000)!=0);
}
int main(){
  test_ring(); test_colors(); test_strips(); test_profile();
  puts("PASS: 10000 shader packets, 20000 register ranges, 131072 RGB565 conversions, 130 pitched mips, 256 dirty masks, 4 profiles");
}
"""
with tempfile.TemporaryDirectory() as d:
    binary = Path(d) / "render_test"
    subprocess.run([os.environ.get("CXX", "g++"), *shlex.split(os.environ.get("TEST_CXXFLAGS", "")),
                    "-std=c++20", "-O3", "-x", "c++",
                    "-", "-o", str(binary)], input=source, text=True, check=True)
    subprocess.run([*shlex.split(os.environ.get("TEST_RUNNER", "")), str(binary)], check=True)
