"""Compile the real ring loop, wait packet and shader probe with deterministic host doubles."""
import os
from pathlib import Path
import subprocess
import tempfile

gpu = Path("wtno/src/wtno_gpu.cpp").read_text()
sh = Path("wtno/src/wtno_shaders.cpp").read_text()


def extract(src, start, end):
    i = src.index(start)
    return src[i:src.index(end, i)]


source = r"""
#include <array>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <functional>
#include <mutex>
#include <unordered_map>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif
#define WTNO_DEKO3D 1
#define REXLOG_WARN(...) ((void)0)
namespace fmt { template<class... Args> int format(const char*, Args...){return 1;} }
using namespace std::chrono_literals;
struct Clock : std::chrono::steady_clock {
  static inline time_point t{1s};
  static time_point now(){ return t += 10us; }
};
constexpr auto kWaitRegMemMax = 200ms;
namespace rex {
namespace memory {
template<class T> T load_and_swap(const uint8_t* p) {
  uint32_t v; std::memcpy(&v,p,4); return __builtin_bswap32(v);
}
template<class T> void store_and_swap(uint8_t* p, T v) {
  auto w=__builtin_bswap32(v); std::memcpy(p,&w,4);
}
}
namespace graphics { constexpr unsigned XE_GPU_REG_COHER_STATUS_HOST=1; }
namespace thread { void MaybeYield(){} void Sleep(Clock::duration d){ Clock::t+=d; } }
}
namespace xenos { constexpr int PM4_WAIT_REG_MEM=1; }
""" + extract(gpu, "struct Reader {", "// Register base of") + r"""
struct Probe {
  struct Cv {
    std::function<void()> step;
    bool wait_for(std::unique_lock<std::mutex>&, Clock::duration d, auto ready) {
      assert(!ready()); Clock::t+=d; step(); return ready();
    }
  } ring_cv_;
  std::mutex ring_mutex_;
  struct Memory {
    uint8_t bytes[128]{};
    uint8_t* TranslatePhysical(uint32_t p){ return bytes+p; }
  } mem, *memory_=&mem;
  struct Renderer {
    unsigned polls=0, outstanding=0, uploads=0, result=0;
    bool CompletarZpd(bool force) {
      if(force) {
        ++polls;
        if(outstanding && !--outstanding) result=42;
      }
      return outstanding != 0;
    }
    void EsperarSubidas(){ ++uploads; }
  } renderer, *destinos_=&renderer;
  std::atomic<bool> active_{true};
  std::atomic<uint32_t> ring_generation_{1}, write_pointer_{1}, ring_words_{8},
                        ring_base_{16}, read_pointer_writeback_{4};
  uint32_t registers_[2]{}, waits_cut_short_=0, reg_mem_waits_=0;
  uint64_t reg_mem_wait_ns_=0;
  uint32_t ReadMemory(unsigned){ return renderer.result; }
  uint32_t Register(unsigned p){ return registers_[p]; }
  int attempts=0, packets=0;
  void Report(){}
  unsigned reports=0;
  void LogPerf(int n){ reports+=n; }
  bool Packet(Reader& r,int){
    assert(++attempts < 10);
    if(r.Pending()<3) return false;
    ++packets; r.Skip(3); return true;
  }
  uint32_t read(){ return rex::memory::load_and_swap<uint32_t>(mem.bytes+4); }
  struct { unsigned draws=100; } frame_;
""" + extract(gpu, "  struct RingPhases {", "  // Only the ring thread") + extract(
    gpu, "  int RingLoop() {", "  // One line every"
) + extract(gpu, "  Clock::time_point last_perf_swap_", "  void FrameTraceSwap()") + r"""
  void wait(uint32_t info){
    uint32_t count=5;
    uint32_t params[]={info,0,42,~0u,0};
    for(auto& p:params) p=__builtin_bswap32(p);
    Reader data{reinterpret_cast<uint8_t*>(params),0,0,5};
    switch(1){
""" + extract(gpu, "      case xenos::PM4_WAIT_REG_MEM:", "      case xenos::PM4_REG_RMW:") + r"""
    }
  }
};
void test_ring(){
  Probe p; p.measure_swaps_=true;
  p.renderer.outstanding=1;
  int step=0;
  p.ring_cv_.step=[&]{
    switch(++step){
      case 1: assert(p.attempts==1 && !p.read()); break; // timeout on incomplete packet
      case 2: assert(p.attempts==1 && p.renderer.result==42); p.write_pointer_=7; break;
      case 3: assert(p.read()==6); p.write_pointer_=9; break; // wraps to word 1
      case 4: assert(p.read()==1); p.ring_generation_++; break; // same producer, new ring
      case 5: assert(p.read()==0); p.write_pointer_=3; break;
      case 6: assert(p.read()==3); p.active_=false; break;
      default: assert(false);
    }
  };
  p.RingLoop();
  assert(step==6 && p.packets==4 && p.phases_.partials==3 && p.renderer.uploads==5);
  assert(p.phases_.zpd_polls==1);
  for(int i=0;i<=300;++i) {
    p.MeasureSwapInterval(Clock::now());
    Clock::t+=20ms;
  }
  assert(p.reports==6);
  assert(!p.perf_count_ && !p.phase_ns_ && !p.phases_.partials);
}
void test_wait(){
  Probe p; p.renderer.outstanding=2;
  p.wait(0x13); // memory equal, query needs submit and poll
  assert(p.renderer.result==42 && p.renderer.polls==2 && !p.waits_cut_short_);
  assert(p.reg_mem_waits_==1 && p.reg_mem_wait_ns_<1000000);
  p.wait(0x13); // already ready
  assert(p.renderer.polls==2 && p.reg_mem_waits_==1);
  p.renderer.outstanding=1;
  p.wait(3); // unrelated register, timeout remains in place
  assert(p.waits_cut_short_==1 && p.renderer.polls==2);
}
struct EntradaShader {};
struct Biblioteca {
  struct Datos {
    bool cargada=true;
    std::mutex mutex;
    struct { unsigned cargas=0, por_direccion=0; } estadisticas;
""" + extract(sh, "  struct Validada {", "  std::unordered_map<uint64_t, const EntradaShader*> aprendidas") + extract(
    sh, "  const EntradaShader* BuscarValidada(", "  uint32_t avisos_objetos"
) + r"""
  } storage, *datos_=&storage;
  const EntradaShader* PixelValidado(uint32_t, const uint8_t*, uint32_t);
};
""" + extract(sh, "const EntradaShader* Biblioteca::PixelValidado(", "const EntradaShader* Biblioteca::Identificar(") + r"""
void test_ps(){
  Biblioteca b; EntradaShader entry;
  auto& d=b.storage;
  std::array<uint8_t, 1024> src{};
  for(unsigned n=4;n<256;++n){
    auto& slots=d.validadas[16].entradas;
    slots={};
    slots[n%4]={&entry,n,11,22,33,false};
    for(unsigned i=0;i<n;++i) rex::memory::store_and_swap(src.data()+i*4,
      i==0?11u:i==n/2?22u:i==n-1?33u:0u);
    auto hit=[&]{return b.PixelValidado(0x20000010,src.data(),n);};
    assert(hit()==&entry);
    for(unsigned i:{0u,n/2,n-1}){
      src[i*4]^=1; assert(!hit()); src[i*4]^=1;
    }
    slots[n%4].vertices=true; assert(!hit());
    d.validadas.erase(16); assert(!hit());
  }
  assert(d.estadisticas.cargas==252 && d.estadisticas.por_direccion==252);
}
int main(){test_ring(); test_wait(); test_ps(); puts("ring, waits, diagnostics and shader probes passed");}
"""
with tempfile.TemporaryDirectory() as folder:
    binary = Path(folder) / "ring"
    subprocess.run([os.getenv("CXX", "c++"), "-std=c++23", "-O2", "-Wall", "-Wextra",
                    "-x", "c++", "-", "-o", binary], input=source, text=True, check=True)
    subprocess.run([binary], check=True, timeout=10)
