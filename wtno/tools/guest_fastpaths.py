"""Optimize only the build mirror produced by prepare_tree.py, never the generated originals."""
from collections import Counter
import os
from pathlib import Path
import re
import sys

# ReXGlue v0.10.0 integer helpers. No floating-point expressions or partial
# vector loads are reassociated. Unexpected source shapes use the SDK path.
HELPERS = {
    b"perm_epi8_": b"Permute",
    b"vsl": b"ShiftBitsLeft",
    b"vslo": b"ShiftBytes<true>",
    b"vsro": b"ShiftBytes<false>",
    b"sllv_epi16": b"ShiftHalfwords<true>",
    b"srlv_epi16": b"ShiftHalfwords<false>",
    b"avg_epi8": b"Average8",
    b"avg_epi16": b"Average16",
    b"avg_epi32": b"Average32",
    b"cmpgt_epu8": b"Greater8",
    b"cmpgt_epu16": b"Greater16",
}
HELPER = re.compile(rb"rex::ppc::simde_mm_(" + b"|".join(HELPERS) + rb")\(")
# VectorMaskL at offset zero is the full 16-byte endian reversal. Indexed
# VectorMaskL/R accesses have different semantics and must never match.
REVERSE = re.compile(
    rb"simde_mm_shuffle_epi8\((simde_mm_load_si128\(\(simde__m128i\*\)"
    rb"(?:REX_RAW_ADDR\([\w.]+\)|[\w.]+\.u8)\)), "
    rb"simde_mm_load_si128\(\(simde__m128i\*\)VectorMaskL\)\)"
)
HINT = re.compile(rb"(?m)^([ \t]*// db16cyc[ \t]*)(\r?\n)(?![ \t]*simde_mm_pause\()")
FUNCTION = re.compile(rb"(?m)(?=^DEFINE_REX_FUNC\(\w+\) *\{)")


def optimize(data, counts):
    def helper(m):
        counts[m[1].decode()] += 1
        return b"wtno::vmx::" + HELPERS[m[1]] + b"("

    if b"rex::ppc::simde_mm_" in data:
        data = HELPER.sub(helper, data)
    if b"VectorMaskL" in data:
        data, n = REVERSE.subn(rb"wtno::vmx::Reverse(\1)", data)
        counts["reverse"] += n
    if b"// db16cyc" in data:
        # Only restore empty delay hints inside known generated functions.
        # D3D already has a native wait hook. Never double its backoff.
        parts = FUNCTION.split(data)
        for i in range(1, len(parts)):
            if not parts[i].startswith(b"DEFINE_REX_FUNC(sub_82E8FC50)"):
                parts[i], n = HINT.subn(rb"\1\2\twtno::vmx::DelayHint();\2", parts[i])
                counts["delay"] += n
        data = b"".join(parts)
    return data


def install(src, tree, cache):
    counts = Counter()
    files = 0
    for original in src.rglob("*.cpp"):
        if original.name == "wtno_register.cpp":
            continue
        rel = original.relative_to(src)
        link = tree / rel
        if not link.is_symlink() or link.resolve() != original.resolve():
            raise RuntimeError(f"Expected a fresh prepare_tree.py mirror at {link}")
        data = original.read_bytes()
        optimized = optimize(data, counts)
        if optimized == data:
            continue
        # Keep output timestamps stable across CMake reconfigures. Replace
        # the link itself, never write through it into the user's codegen.
        dest = cache / rel
        dest.parent.mkdir(parents=True, exist_ok=True)
        if dest.is_symlink():
            raise RuntimeError(f"Unexpected symlink at {dest}")
        if not dest.exists() or dest.read_bytes() != optimized:
            tmp = dest.with_suffix(".cpp.tmp")
            tmp.write_bytes(optimized)
            os.replace(tmp, dest)
        link.unlink()
        link.symlink_to(dest.resolve())
        files += 1
    print(f"wtno: fast guest paths in {files} files: {dict(counts)}")
    return counts


if __name__ == "__main__":
    install(*(Path(arg).resolve() for arg in sys.argv[1:]))
