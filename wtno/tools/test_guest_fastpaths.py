"""Exercise the Switch build-mirror optimizations without a game or SDK."""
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
}
"""
for eol in (b"\n", b"\r\n"):
    data = sample.replace(b"\n", eol)
    fast = optimize(data, Counter())
    assert fast.count(b"DelayHint();") == 1
    assert fast.replace(b"\twtno::vmx::DelayHint();" + eol, b"") == data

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
        assert install(src, tree, cache)["delay"] == 1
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
