"""Exercise the Switch build-mirror optimizations without a game or SDK."""
import os
import subprocess
from collections import Counter
from pathlib import Path
from tempfile import TemporaryDirectory

from guest_fastpaths import HELPERS, install, optimize

# The masks used for partial loads must retain the SDK shuffle.
shuffle = (b"simde_mm_shuffle_epi8(simde_mm_load_si128((simde__m128i*)REX_RAW_ADDR(ea)), "
           b"simde_mm_load_si128((simde__m128i*)VectorMaskL))")
for source in (shuffle, shuffle.replace(b"REX_RAW_ADDR(ea)", b"ctx.v3.u8")):
    output = optimize(source, Counter())
    assert output.startswith(b"wtno::vmx::Reverse(") and output.count(b"simde_mm_load_si128") == 1
    for mask in (b"&VectorMaskL[i]", b"VectorMaskR", b"VectorMaskL + 16"):
        partial = source.replace(b"VectorMaskL", mask)
        assert optimize(partial, Counter()) == partial

for old, new in HELPERS.items():
    args = b"(src, other)"
    assert optimize(b"rex::ppc::simde_mm_" + old + args, Counter()) == b"wtno::vmx::" + new + args

sample = b"""DEFINE_REX_FUNC(sub_00000001) {
    // db16cyc
    // db16cyc
    simde_mm_pause();
}
DEFINE_REX_FUNC(sub_82E8FC50) {
    // db16cyc
    simde_mm_pause();
}
"""
for eol in (b"\n", b"\r\n"):
    data = sample.replace(b"\n", eol)
    fast = optimize(data, Counter())
    assert fast.count(b"DelayHint();") == 2
    assert fast.count(b"simde_mm_pause();") == 1  # only inside sub_82E8FC50
    assert optimize(fast, Counter()) == fast

with TemporaryDirectory() as folder:
    root = Path(folder)
    src, tree, cache = (root / k for k in ("src", "mirror", "cache"))
    src.mkdir()
    tree.mkdir()
    cpp = src / "worker.cpp"
    cpp.write_bytes(sample)
    link = tree / cpp.name
    for i in range(2):
        link.symlink_to(cpp)
        assert install(src, tree, cache)["delay"] == 2
        assert link.resolve() != cpp and cpp.read_bytes() == sample
        if i:
            assert link.stat().st_mtime_ns == stamp
        stamp = link.stat().st_mtime_ns
        link.unlink()
    cpp.write_bytes(b"int unchanged;")
    link.symlink_to(cpp)
    assert not install(src, tree, cache)
    assert link.resolve() == cpp
print("PASS: full/partial loads, VMX helpers, wait hooks and safe incremental regeneration")
for field, flag in [(b"s32", b"true"), (b"u32", b"false")]:
    words = b"\n\t".join(b"ctx.v5.%s[%d] = v30.%s[%d] >> (ctx.v5.u8[%d] & 0x1F);"
                         % (field, i, field, i, i*4) for i in range(4))
    assert optimize(words, Counter()) == b"wtno::vmx::ShiftRight<" + flag + b">(ctx.v5.u8, v30.u8, ctx.v5.u8);"
    wrong = words.replace(b"u8[8]", b"u8[7]")
    assert optimize(wrong, Counter()) == wrong
color = b"\r\n".join(b"vTemp.u32[%d] = ctx.v6.u8[%d] | 0x3F800000;" % (i, j)
                     for i, j in enumerate([3, 0, 1, 2]))
assert optimize(color, Counter()) == b"wtno::vmx::UnpackColor(vTemp.u8, ctx.v6.u8);"
bad = color.replace(b"u8[2]", b"u8[3]")
assert optimize(bad, Counter()) == bad
for field, width, lane, shift in [(16, 2, 7, 1), (32, 4, 3, 2)]:
    store = b"REX_STORE_U%d(ea, v33.u%d[%d - ((ea & 0xF) >> %d)]);" % (field, field, lane, shift)
    assert optimize(store, Counter()) == b"REX_STORE_U%d(ea, wtno::vmx::Lane<%d>(v33.u8, ea));" % (field, width)
    wrong = store.replace(b"0xF", b"0x7")
    assert optimize(wrong, Counter()) == wrong
for addr in (b"ctx.r4.u32 + -8", b"r11.u32 + ctx.r8.u32"):
    stfs = b"temp.f32 = float(ctx.f2.f64);\r\n\tREX_STORE_U32(" + addr + b", temp.u32);"
    assert optimize(stfs, Counter()) == (b"temp.f32 = float(ctx.f2.f64);\r\n\t"
                                         b"wtno::vmx::StoreBEFloat(REX_RAW_ADDR(" + addr + b"), temp.f32);")
    for bad in (stfs.replace(b"REX_STORE", b"REX_MM_STORE"), stfs.replace(b"temp.u32", b"r3.u32")):
        assert optimize(bad, Counter()) == bad
    lfs = b"temp.u32 = REX_LOAD_U32(" + addr + b");\n\tctx.f0.f64 = double(temp.f32);"
    assert optimize(lfs, Counter()) == (b"temp.f32 = wtno::vmx::LoadBEFloat(REX_RAW_ADDR(" + addr +
                                        b"));\n\tctx.f0.f64 = double(temp.f32);")
    for bad in (lfs.replace(b"REX_LOAD", b"REX_MM_LOAD"), lfs.replace(b"temp.f32", b"temp.s32")):
        assert optimize(bad, Counter()) == bad

for side, limit, body in (
        (b"true", b"(16 - (ea & 0xF))", b"ea + i, ctx.v3.u8[15 - i]"),
        (b"false", b"(ea & 0xF)", b"ea - i - 1, v30.u8[i]")):
    for eol in (b"\n", b"\r\n"):
        loop = (b"\tfor (size_t i = 0; i < " + limit + b"; i++)" + eol +
                b"\t\tREX_STORE_U8(" + body + b");")
        fast = optimize(loop, Counter())
        assert b"DirectVectorStore(ea)" in fast and b"StorePartial<" + side + b">(" in fast
        assert b"else " + loop.lstrip() in fast and optimize(fast, Counter()) == fast
        for bad in (loop.replace(b"0xF", b"0x7"), loop.replace(b"REX_STORE", b"REX_MM_STORE"),
                    loop.replace(b"u8[", b"u8[1 + ")):
            assert optimize(bad, Counter()) == bad

poll = b"""DEFINE_REX_FUNC(sub_82001010) {
loc_82001010:
    // lwz r11,8(r3)
    r11.u64 = REX_LOAD_U32(ctx.r3.u32 + 8);
    // cmpwi cr6,r11,1
    cr6.compare<int32_t>(r11.s32, 1, ctx.xer);
    // beq 0x82001010
    if (cr6.eq) goto loc_82001010;
}
"""
for before, after in [(b"sub_82001010", b"sub_82E8FC50"), (b"REX_LOAD", b"REX_MM_LOAD"),
                      (b"ctx.r3", b"ctx.r11"), (b"cr6.eq", b"!cr6.eq"), (b"cr6.eq", b"cr5.eq"),
                      (b"r11.s32", b"r10.s32"), (b"1010;", b"1014;"),
                      (b"// beq", b"do_work(); // beq"), (b"// lwz", b"loc_82001011: // lwz")]:
    bad = poll.replace(before, after)
    assert optimize(bad, Counter()) == bad
for eol in (b"\n", b"\r\n"):
    counts = Counter()
    fast = optimize(poll.replace(b"\n", eol), counts)
    assert counts["poll_word"] == 1 and fast.count(b"WaitOnWord(") == 1
    assert optimize(fast, Counter()) == fast

# Exercise the generated control flow and actual wait guard with a kernel stub.
countdown = poll.replace(b"sub_82001010", b"sub_82001020").replace(
    b"r11.s32, 1,", b"r11.s32, 0,").replace(b"if (cr6.eq)", b"if (!cr6.eq)")
counts = Counter()
zero_fast = optimize(countdown, counts)
assert counts["poll_zero"] == 1 and optimize(zero_fast, Counter()) == zero_fast
for old, new in [(b"ctx.r3", b"ctx.r11"), (b"REX_LOAD", b"REX_MM_LOAD"),
                 (b"// cmpwi", b"do_work(); // cmpwi"), (b"sub_82001020", b"sub_82E8FC50")]:
    bad = countdown.replace(old, new)
    assert optimize(bad, Counter()) == bad
cpu = (Path(__file__).resolve().parents[1] / "src/wtno_cpu.cpp").read_text()
wait = cpu[cpu.index("void WaitOnWord("):cpu.index("// Called every 256")]
source = r"""
#include <cassert>
#include <bit>
#include <initializer_list>
#include <cstdint>
union R { uint64_t u64; uint32_t u32; int32_t s32; };
struct { R r3; int xer; } ctx;
struct CR { bool eq; template<class T> void compare(T a,T b,int) {eq=a==b;} } cr6;
R r11;
unsigned reads, waits, limit;
bool locked, masked, countdown;
unsigned step;
bool ppc_msr_cerrojo_global_(){return locked;}
bool ppc_msr_profundidad_(){return masked;}
alignas(4) char memory[8];
constexpr int ArbitrationType_WaitIfEqual = 2;
void svcWaitForAddress(void* p,int type,int64_t value,int64_t timeout) {
    assert(p==memory && type==2 && value==__builtin_bswap32(r11.u32) && timeout==10000);
    ++waits;
}
namespace wtno::vmx {
""" + wait + r"""
}
#define DEFINE_REX_FUNC(name) void name()
#define REX_RAW_ADDR(addr) (memory + ((addr)&3))
uint32_t REX_LOAD_U32(uint32_t addr) {
    assert(addr==ctx.r3.u32+8 && reads<=limit);
    ++reads;
    if(countdown) return reads<=limit ? 1+(reads-1)/step : 0;
    return reads<=limit ? 1 : 42;
}
""" + fast.decode() + zero_fast.decode() + r"""
int main() {
    for(unsigned mode=0;mode<7;++mode) {
        locked=mode==1; masked=mode==2;
        ctx.r3.u32=mode==3 ? 1 : mode==4 ? 0x7FC00000u : mode==5 ? 0xA0000000u :
                   mode==6 ? 0x7EFFFFF8u : 0x82000000u;
        countdown=false;
        for(limit=0;limit<1026;++limit) {
            reads=waits=0;
            sub_82001010();
            assert(waits==(mode==0 ? limit/256 : 0));
            assert(reads==limit+1 && r11.u64==42 && !cr6.eq);
        }
        countdown=true;
        for(unsigned s : {1u, 512u, 1023u, 1024u, 1025u, 2048u, 8192u}) {
            step=s;
            for(unsigned n : {0u, 1u, 1023u, 1024u, 1025u, 2048u, 4097u}) {
                limit=n; reads=waits=0;
                sub_82001020();
                unsigned pauses=(limit/step)*(step/1024)+(limit%step)/1024;
                assert(waits==(mode==0 ? pauses : 0));
                assert(reads==limit+1 && r11.u64==0 && cr6.eq);
            }
        }
    }
}
"""
with TemporaryDirectory() as folder:
    binary = Path(folder) / "poll_test"
    subprocess.run([os.environ.get("CXX", "g++"), "-std=c++20", "-O2", "-x", "c++",
                    "-", "-o", str(binary)], input=source, text=True, check=True)
    subprocess.run([str(binary)], check=True)
print("PASS: generated operations, 7525 poll cases, guarded waits and register results")

# Keep lvrx's zero guard outside the shuffle to avoid an extra memory access.
aligned = b"simde_mm_load_si128((simde__m128i*)REX_RAW_ADDR(temp.u32 & ~0xF))"
for side, flag in [(b"L", b"true"), (b"R", b"false")]:
    vector = (b"simde_mm_shuffle_epi8(" + aligned + b", simde_mm_load_si128((simde__m128i*)&VectorMask" +
              side + b"[(temp.u32 & 0xF) * 16]))")
    expr = b"temp.u32 & 0xF ? " + vector + b" : simde_mm_setzero_si128()"
    assert optimize(expr, Counter()) == expr.replace(vector, b"wtno::vmx::Partial<" + flag + b">(" +
                                                    aligned + b", temp.u32)")
    bad = vector.replace(b" * 16", b" * 8")
    assert optimize(bad, Counter()) == bad

v = b"simde_mm_load_si128((simde__m128i*)ctx.v2.u8)"
perm = b"rex::ppc::simde_mm_perm_epi8_(" + v + b", " + v + b", " + v + b")"
assert optimize(perm, Counter()) == b"wtno::vmx::PermuteOne(" + v + b", " + v + b")"
assert optimize(perm.replace(b"v2",b"v1",1), Counter()).startswith(b"wtno::vmx::Permute(")
for width in (32, 64):
    stmt = (b"cr0.eq = __sync_bool_compare_and_swap(reinterpret_cast<uint%d_t*>(REX_RAW_ADDR(ea)), "
            b"reserved.s%d, __builtin_bswap%d(ctx.r3.s%d));" % ((width,) * 4))
    assert optimize(stmt, Counter()) == stmt.replace(b"__sync_bool_compare_and_swap", b"wtno::vmx::StoreConditional")
    bad = stmt.replace(b"reserved.", b"temp.")
    assert optimize(bad, Counter()) == bad

leaf = b"""DEFINE_REX_FUNC(sub_82100000) {
    REX_FUNC_PROLOGUE();
    if (ctx.r4.u32 == 0) return;
loc_82100004:
    ctx.r3.u64 += REX_LOAD_U8(ctx.r4.u32);
    ctx.r4.u32 -= 1;
    ctx.v3.u32[0] = ctx.v3.u32[0] + ctx.r3.u32;
    if (ctx.r3.u32 == 19) return;
    if (ctx.r4.u32) goto loc_82100004;
    ctx.r3.u64 ^= ctx.v3.u32[0];
}
"""
for unsafe in (b"sub_82120000(ctx, base);", b"REX_CALL_INDIRECT_FUNC(ctr.u32);",
               b"ppc_trap(ctx, base, 0);", b"REX_MM_LOAD_U32(ea);", b"ppc_setjmp(env);",
               b"REX_ENTER_GLOBAL_LOCK();", b"wtno::vmx::DelayHint();", b"SEH_TRY {}"):
    bad = leaf.replace(b"    ctx.r3.u64 +=", b"    " + unsafe + b" ctx.r3.u64 +=")
    assert optimize(bad, Counter()) == bad
forward = leaf.replace(b"loc_82100004:", b"loc_82100000:").replace(
    b"    ctx.r3.u64 ^=", b"loc_82100004:\n    ctx.r3.u64 ^=")
assert optimize(forward, Counter()) == forward
counts = Counter()
fast = optimize(leaf, counts)
assert counts["leaf_registers"] == 3 and counts["leaf_loops"] == 1
assert optimize(fast, Counter()) == fast
assert optimize(leaf.replace(b"\n", b"\r\n"), Counter()) == fast.replace(b"\n", b"\r\n")
source = r"""
#include <cassert>
#include <cstdint>
#include <cstring>
union R { uint64_t u64; uint32_t u32; };
union V { uint32_t u32[4]; };
struct State { R r3, r4; V v3; };
#define DEFINE_REX_FUNC(name) void name(State& ctx, const uint8_t* base)
#define REX_FUNC_PROLOGUE()
#define REX_LOAD_U8(addr) (*(const volatile uint8_t*)(base+(addr)))
""" + leaf.decode() + fast.decode().replace("sub_82100000", "optimized") + r"""
int main(){
  uint8_t mem[256];
  for (unsigned i=0;i<256;++i) mem[i]=i%7;
  for(unsigned n=0;n<256;++n) for(unsigned seed=0;seed<32;++seed){
    State a{{seed},{0xabcdef0000000000ull+n},{{seed,1,2,3}}}, b=a;
    sub_82100000(a,mem);
    optimized(b,mem);
    assert(!std::memcmp(&a,&b,sizeof a));
  }
}
"""
with TemporaryDirectory() as folder:
    binary = Path(folder) / "leaf_test"
    subprocess.run([os.environ.get("CXX", "g++"), "-std=c++20", "-O3", "-x", "c++",
                    "-", "-o", str(binary)], input=source, text=True, check=True)
    subprocess.run([str(binary)], check=True)
print("PASS: 8192 leaf loop exits, conditional stores, one-source permutations and partial loads")
