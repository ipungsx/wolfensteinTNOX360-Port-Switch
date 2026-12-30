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


# Additional ReXGlue v0.10.0 shapes. Require identical registers on every
# line of a vector op, otherwise leave the whole instruction to the SDK.
VR = rb"(?:ctx\.)?v[0-9]+"
GPR = rb"(?:ctx\.)?r[0-9]+"
NL = rb"\r?\n[ \t]*"
SHIFT = re.compile(
    rb"\b(" + VR + rb")\.([su]32)\[0\] = (" + VR + rb")\.\2\[0\] >> \((" +
    VR + rb")\.u8\[0\] & 0x1F\);" +
    b"".join(NL + rb"\1\.\2\[%d\] = \3\.\2\[%d\] >> \(\4\.u8\[%d\] & 0x1F\);"
             % (i, i, 4 * i) for i in range(1, 4))
)
COLOR = re.compile(
    rb"\bvTemp\.u32\[0\] = (" + VR + rb")\.u8\[3\] \| 0x3F800000;" +
    b"".join(NL + rb"vTemp\.u32\[%d\] = \1\.u8\[%d\] \| 0x3F800000;"
             % (i, i - 1) for i in range(1, 4))
)
LANES = [
    (width, re.compile(
        rb"REX_STORE_U%d\(ea, (" % (width * 8) + VR +
        rb")\.u%d\[%d - \(\(ea & 0xF\) >> %d\)\]\);" % (width * 8, 16 // width - 1, shift)))
    for width, shift in ((2, 1), (4, 2))
]
LFS = re.compile(
    rb"\btemp\.u32 = REX_LOAD_U32\((" + GPR + rb"\.u32 \+ (?:-?[0-9]+|" +
    GPR + rb"\.u32))\);(?=" + NL + rb"(?:ctx\.)?f[0-9]+\.f64 = double\(temp\.f32\);)"
)

# Only wait while equal to a constant. No bne (which can observe changing
# values), calls, additional labels, counters, MMIO or atomic operations.
NEXT = NL + rb"(?://[^\r\n]*" + NL + rb")?"
POLL = re.compile(
    rb"(?m)^[ \t]*(?P<label>loc_[0-9A-Fa-f]{8}):(?P<body>" + NEXT +
    rb"(?P<reg>" + GPR + rb")\.u64 = REX_LOAD_U32\((?P<addr>(?P<base>" +
    GPR + rb")\.u32 \+ -?[0-9]+)\);" + NEXT +
    rb"(?P<cr>(?:ctx\.)?cr[0-7])\.compare<u?int32_t>\((?P=reg)\.[su]32, -?[0-9]+, (?:ctx\.)?xer\);" +
    NEXT + rb")if \((?P=cr)\.eq\) goto (?P=label);[ \t]*(?=\r?$)"
)


def replace_poll(m):
    if m["reg"].split(b".")[-1] == m["base"].split(b".")[-1]:
        return m[0]  # linked traversal, not a fixed address
    eol = b"\r\n" if b"\r\n" in m["body"] else b"\n"
    # A block after the original label avoids crossing an initialization
    # from another goto. The loop always runs the original load and compare.
    return eol.join([
        m["label"] + b": {",
        b"\tunsigned wtnoSpins = 0;",
        b"\tfor (;;) {" + m["body"] + b"if (!" + m["cr"] + b".eq) break;",
        b"\t\tif (++wtnoSpins == 256) {",
        b"\t\t\twtnoSpins = 0;",
        b"\t\t\tconst uint32_t wtnoAddr = " + m["addr"] + b";",
        b"\t\t\tif (wtnoAddr < 0x7FC00000u || (wtnoAddr >= 0x80000000u && wtnoAddr < 0xA0000000u))",
        b"\t\t\t\twtno::vmx::WaitOnWord(REX_RAW_ADDR(wtnoAddr), " + m["reg"] + b".u32);",
        b"\t\t}",
        b"\t}",
        b"}",
    ])


def optimize_guest(data, counts):
    def shift(m):
        signed = b"true" if m[2] == b"s32" else b"false"
        return (b"wtno::vmx::ShiftRight<" + signed + b">(" + m[1] + b".u8, " +
                m[3] + b".u8, " + m[4] + b".u8);")

    if b"& 0x1F);" in data:
        data, n = SHIFT.subn(shift, data)
        counts["shift_right"] += n
    if b"0x3F800000;" in data:
        data, n = COLOR.subn(rb"wtno::vmx::UnpackColor(vTemp.u8, \1.u8);", data)
        counts["unpack_color"] += n
    if b"((ea & 0xF) >>" in data:
        for width, pattern in LANES:
            data, n = pattern.subn(
                rb"REX_STORE_U%d(ea, wtno::vmx::Lane<%d>(\1.u8, ea));" % (8 * width, width), data)
            counts["store_lane"] += n
    if b"double(temp.f32)" in data:
        data, n = LFS.subn(rb"temp.f32 = wtno::vmx::LoadBEFloat(REX_RAW_ADDR(\1));", data)
        counts["load_float"] += n
    return data


def optimize(data, counts):
    data = optimize_guest(data, counts)

    def poll(m):
        replacement = replace_poll(m)
        if replacement != m[0]:
            counts["poll_word"] += 1
        return replacement

    def helper(m):
        counts[m[1].decode()] += 1
        return b"wtno::vmx::" + HELPERS[m[1]] + b"("

    if b"rex::ppc::simde_mm_" in data:
        data = HELPER.sub(helper, data)
    if b"VectorMaskL" in data:
        data, n = REVERSE.subn(rb"wtno::vmx::Reverse(\1)", data)
        counts["reverse"] += n
    if b"// db16cyc" in data or (b".eq) goto loc_" in data and b"REX_LOAD_U32" in data):
        # Only change waits inside known generated functions.
        # D3D already has a native wait hook. Never double its backoff.
        parts = FUNCTION.split(data)
        for i in range(1, len(parts)):
            if not parts[i].startswith(b"DEFINE_REX_FUNC(sub_82E8FC50)"):
                parts[i], n = HINT.subn(rb"\1\2\twtno::vmx::DelayHint();\2", parts[i])
                counts["delay"] += n
                if b".eq) goto loc_" in parts[i] and b"REX_LOAD_U32" in parts[i]:
                    parts[i] = POLL.sub(poll, parts[i])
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
