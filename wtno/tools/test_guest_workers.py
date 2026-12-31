"""Differential test of emitted loop bodies. Also run on AArch64 for actual exclusives."""
from collections import Counter
import os
from pathlib import Path
import shlex
import subprocess
from tempfile import TemporaryDirectory

from guest_fastpaths import optimize
from guest_workers import interlocked, optimize_loops


def operation(math, src):
    return b"""DEFINE_REX_FUNC(sub_82001000) {
    REX_FUNC_PROLOGUE();
loc_82001004:
    // lwarx r11,0,r3
    ea = ctx.r3.u32;
    reserved.u32 = *(uint32_t*)REX_RAW_ADDR(ea);
    r11.u64 = __builtin_bswap32(reserved.u32);
""" + (b"    " + math + b"\n" if math else b"") + b"""    // stwcx.
    ea = ctx.r3.u32;
    cr0.lt = 0;
    cr0.gt = 0;
    cr0.eq = __sync_bool_compare_and_swap(reinterpret_cast<uint32_t*>(REX_RAW_ADDR(ea)), reserved.s32, __builtin_bswap32(""" + src + b""".s32));
    cr0.so = ctx.xer.so;
    // bne
    if (!cr0.eq) goto loc_82001004;
}
"""


add = operation(b"ctx.r4.s64 = r11.s64 + 1;", b"ctx.r4")
operations = [
    add,
    operation(b"r11.s64 = r11.s64 + -1;", b"r11"),
    operation(b"ctx.r4.u64 = r11.u64 + ctx.r5.u64;", b"ctx.r4"),
    operation(b"r11.u64 = ctx.r5.u64 + r11.u64;", b"r11"),
    operation(b"", b"ctx.r5"),
]
for bad in [add.replace(b"r11", b"ctx.r3"), add.replace(b"ctx.r4", b"ctx.r3"),
            add.replace(b"r3.u32;", b"r4.u32;", 1), add.replace(b"!cr0.eq", b"cr0.eq"),
            add.replace(b"+ 1;", b"+ 1; ctx.r6.u64++;"), add.replace(b"04;", b"08;"),
            add.replace(b"r11.s64", b"ctx.r6.s64"), add.replace(b"reserved.s32", b"r11.s32"),
            operation(b"ctx.r5.u64 = r11.u64 + ctx.r5.u64;", b"ctx.r5"),
            operation(b"", b"r11"), operation(b"r11.u64 = r11.u64 + r11.u64;", b"r11")]:
    assert interlocked(bad, Counter()) == bad

# Also test ReXGlue v0.10.0 std::atomic compare_exchange_strong with MSR lock wrapper.
v10_add = b"""DEFINE_REX_FUNC(sub_82002000) {
    REX_FUNC_PROLOGUE();
loc_82002004:
    // mfmsr r9
    ctx.r9.u64 = REX_CHECK_GLOBAL_LOCK();
    // mtmsrd r13,1
    ctx.msr = (ctx.r13.u32 & 0x8020) | (ctx.msr & ~0x8020);
    REX_ENTER_GLOBAL_LOCK();
    // lwarx r10,0,r11
    ea = r11.u32;
    reserved_address = ea;
    reserved.u32 = *(uint32_t*)REX_RAW_ADDR(ea);
    ctx.r10.u64 = __builtin_bswap32(reserved.u32);
    // addi r10,r10,-1
    ctx.r10.s64 = ctx.r10.s64 + -1;
    // stwcx. r10,0,r11
    ea = r11.u32;
    cr0.lt = 0;
    cr0.gt = 0;
    cr0.eq = reserved_address == ea && reinterpret_cast<std::atomic<uint32_t>*>(REX_RAW_ADDR(ea))->compare_exchange_strong(reserved.u32, __builtin_bswap32(ctx.r10.u32), std::memory_order_acq_rel, std::memory_order_acquire);
    reserved_address = ~uint64_t(0);
    // mtmsrd r9,1
    ctx.msr = (ctx.r9.u32 & 0x8020) | (ctx.msr & ~0x8020);
    REX_LEAVE_GLOBAL_LOCK();
    // bne 0x82002004
    if (!cr0.eq) goto loc_82002004;
}
"""
c_v10 = Counter()
fast_v10 = optimize(v10_add, c_v10)
assert c_v10["interlocked_add"] == 1 and b"wtno::vmx::AddBE32" in fast_v10
assert b"REX_ENTER_GLOBAL_LOCK();" in fast_v10 and b"REX_LEAVE_GLOBAL_LOCK();" in fast_v10
assert b"reserved_address = ~uint64_t(0);" in fast_v10 and optimize(fast_v10, Counter()) == fast_v10
assert interlocked(v10_add.replace(b"REX_LEAVE_GLOBAL_LOCK();", b""), Counter()) == v10_add.replace(b"REX_LEAVE_GLOBAL_LOCK();", b"")

loop = b"""DEFINE_REX_FUNC(sub_82001000) {
    REX_FUNC_PROLOGUE();
    before(ctx, base);
    if (!ctx.r4.u32) return;
    if (ctx.r5.u32) goto loc_82001004;
    ctx.r3.u64 ^= 7;
loc_82001004:
    // Floating point loop
    ctx.fpscr.enableFlushMode();
    ctx.r3.u64 += REX_LOAD_U32(ctx.r4.u32);
    ctx.v3.u32[0] ^= ctx.r3.u32;
    ctx.r4.u32 -= 4;
    REX_STORE_U32(ctx.r4.u32, ctx.v3.u32[0]);
    if (ctx.r4.u32 != 0) goto loc_82001004;
    after(ctx, base);
}
"""
for unsafe in (b"ctx.fpscr.disableFlushMode();", b"sub_82200000(ctx, base);", b"REX_MM_LOAD_U32(ea);",
               b"return;", b"if (ctx.r5.u32) goto loc_82001004;", b"loc_82001010:",
               b"ctx.fpscr.loadFromHost();", b"REX_CALL_INDIRECT_FUNC(ctr.u32);",
               b"REX_ENTER_GLOBAL_LOCK();", b"other_call();", b"other_call ();",
               b"other_call<int>();", b"__atomic_load_n(p, 0);"):
    bad = loop.replace(b"    ctx.r3.u64 +=", b"    " + unsafe + b"\n    ctx.r3.u64 +=")
    assert optimize_loops(bad, Counter()) == bad, unsafe
for bad in [loop.replace(b"// Floating point loop", b"ctx.f1.f64 += 1.0;"),
            loop.replace(b"before(ctx, base);", b"ppc_setjmp(env);"),
            loop.replace(b"ctx.r4.u32 != 0", b"ctx.fpscr.csr != 0"),
            loop.replace(b"ctx.fpscr.enableFlushMode();", b"").replace(b"ctx.r3.u64", b"ctx.r3.u32")]:
    assert optimize_loops(bad, Counter()) == bad

source = r"""
#include <cassert>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <thread>
#include <vector>
#ifdef __aarch64__
#include "wtno_guest_neon.h"
#else
namespace wtno::vmx {
uint32_t AddBE32(uint32_t* p, uint32_t k) {
  uint32_t raw=__atomic_load_n(p,__ATOMIC_SEQ_CST);
  while(!__atomic_compare_exchange_n(p,&raw,__builtin_bswap32(__builtin_bswap32(raw)+k),
                                    false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST)) {}
  return raw;
}
uint32_t ExchangeBE32(uint32_t* p,uint32_t v) {
  return __atomic_exchange_n(p,__builtin_bswap32(v),__ATOMIC_SEQ_CST);
}
}
#endif
struct State {
  union Reg {uint64_t u64; int64_t s64; uint32_t u32; int32_t s32;} r3,r4,r5,r11,reserved;
  uint32_t ea;
  struct {uint32_t lt,gt,eq,so;} cr0,xer;
  struct {uint32_t u32[4];} v3;
  struct {uint32_t mode; void enableFlushMode(){mode|=1;}} fpscr;
};
#define DEFINE_REX_FUNC(name) extern "C" __attribute__((noinline,noipa)) void name(State& __restrict ctx, uint8_t* base)
#define REX_FUNC_PROLOGUE() auto& ea=ctx.ea;auto& cr0=ctx.cr0;auto& reserved=ctx.reserved;auto& r11=ctx.r11
#define REX_RAW_ADDR(x) (base+(x))
#define REX_LOAD_U32(x) __builtin_bswap32(*(volatile uint32_t*)REX_RAW_ADDR(x))
#define REX_STORE_U32(x,y) (*(volatile uint32_t*)REX_RAW_ADDR(x)=__builtin_bswap32(y))
void before(State& ctx,uint8_t*){ctx.r3.u64^=ctx.v3.u32[1];}
void after(State& ctx,uint8_t*){ctx.r5.u64+=ctx.r3.u64;}
"""
pairs = []
for i, body in enumerate(operations + [loop]):
    counts = Counter()
    fast = optimize(body, counts)
    key = "worker_loops" if body == loop else ("interlocked_exchange" if i == 4 else "interlocked_add")
    assert counts[key] == 1 and fast == optimize(fast, Counter()), (counts, fast)
    if body == loop:
        assert counts["loop_flush_checks"] == 1 and counts["worker_registers"] == 1
        assert b"wtno_loop_r4" not in fast and b"wtno_loop_v3" not in fast
    assert optimize(body.replace(b"\n", b"\r\n"), Counter()) == fast.replace(b"\n", b"\r\n")
    for name, code in [(f"reference{i}",body), (f"fast{i}",fast)]:
        source += code.decode().replace("sub_82001000", name)
    pairs.append(f"{{reference{i},fast{i}}}")

source += r"""
using Fn=void(*)(State&,uint8_t*);
struct Pair {Fn slow,fast;};
Pair pairs[]={""" + ",".join(pairs) + r"""};
int main(){
  std::mt19937_64 rng(59);
  for(unsigned i=0;i<8192;i++) for(unsigned op=0;op<6;op++){
    alignas(16) uint32_t mem[130],copy[130];
    for(auto& w:mem)w=rng();
    State a{};
    a.r3.u64=4; a.r4.u64=(rng() & ~uint64_t(UINT32_MAX)) | ((i%129)*4);
    a.r5.u64=(i%2) ? 0 : rng(); a.xer.so=i&1; a.ea=15;
    a.r11.u64=rng();a.reserved.u64=rng();a.fpscr.mode=i%4;
    for(auto& w:a.v3.u32)w=rng();
    if(i<2)mem[1]=i?0xffffffffu:0;
    std::memcpy(copy,mem,sizeof mem);
    State b=a;
    pairs[op].slow(a,(uint8_t*)mem);
    pairs[op].fast(b,(uint8_t*)copy);
    assert(!std::memcmp(mem,copy,sizeof mem) && !std::memcmp(&a,&b,sizeof a));
  }
  constexpr unsigned threads=4, n=16384;
  alignas(16) uint32_t word=0;
  std::vector<std::thread> pool;
  std::vector<uint32_t> returns(threads*n);
  for(unsigned t=0;t<threads;t++) pool.emplace_back([&,t](){
    State state{};
    for(unsigned k=0;k<n;k++){
      fast0(state,(uint8_t*)&word);
      returns[t*n+k]=state.r11.u32;
      assert(state.cr0.eq && state.r4.u64==state.r11.u64+1);
    }
  });
  for(auto& th:pool) th.join();
  std::sort(returns.begin(),returns.end());
  assert(__builtin_bswap32(word)==returns.size());
  for(unsigned k=0;k<returns.size();++k) assert(returns[k]==k);
  puts("PASS: 49152 worker comparisons and 65536 contended increments across four threads");
}
"""
if __name__ == "__main__":
    with TemporaryDirectory() as temp:
        binary = Path(temp)/"worker"
        subprocess.run([os.getenv("CXX","g++"), "-O3", "-std=c++23", "-pthread", "-Iwtno/src",
                        *shlex.split(os.getenv("TEST_CXXFLAGS","")), "-x","c++","-","-o",binary],
                       input=source, text=True, check=True)
        subprocess.run([*shlex.split(os.getenv("TEST_RUNNER","")),binary],check=True)
