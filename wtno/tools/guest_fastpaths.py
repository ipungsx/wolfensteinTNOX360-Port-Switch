"""Optimize only the build mirror produced by prepare_tree.py, never the generated originals."""
from collections import Counter
import os
from pathlib import Path
import re
import sys

from guest_workers import interlocked, optimize_loops, vector_formats

# ReXGlue v0.10.0 helpers. Keep the original floating-point evaluation
# order. Unexpected source shapes use the SDK path.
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
    b"vctsxs": b"ToSigned",
    b"vctuxs": b"ToUnsigned",
}
HELPER = re.compile(rb"rex::ppc::simde_mm_(" + b"|".join(HELPERS) + rb")\(")
# VectorMaskL at offset zero is the full 16-byte endian reversal. Indexed
# VectorMaskL/R accesses have different semantics and must never match.
REVERSE = re.compile(
    rb"simde_mm_shuffle_epi8\((simde_mm_load_si128\(\(simde__m128i\*\)"
    rb"(?:REX_RAW_ADDR\([\w.]+\)|[\w.]+\.u8)\)), "
    rb"simde_mm_load_si128\(\(simde__m128i\*\)VectorMaskL\)\)"
)
HINT = re.compile(rb"(?m)^([ \t]*// db16cyc[ \t]*)(\r?\n)(?:[ \t]*simde_mm_pause\(\);[ \t]*(\r?\n))?(?![ \t]*wtno::vmx::DelayHint\()")
FUNCTION = re.compile(rb"(?m)(?=^DEFINE_REX_FUNC\(\w+\) *\{)")


# Additional ReXGlue v0.10.0 shapes. Require identical registers on every
# line of a vector op, otherwise leave the whole instruction to the SDK.
VR = rb"(?:ctx\.)?v[0-9]+"
VECTOR_LOAD = rb"simde_mm_load_si128\(\(simde__m128i\*\)" + VR + rb"\.u8\)"
PERM_ONE = re.compile(rb"rex::ppc::simde_mm_perm_epi8_\((" + VECTOR_LOAD +
                      rb"), \1, (" + VECTOR_LOAD + rb")\)")
# Preserve the existing aligned load and lvrx's outer zero-offset test.
PARTIAL = re.compile(
    rb"simde_mm_shuffle_epi8\((simde_mm_load_si128\(\(simde__m128i\*\)"
    rb"REX_RAW_ADDR\(temp\.u32 & ~0xF\)\)), "
    rb"simde_mm_load_si128\(\(simde__m128i\*\)&VectorMask([LR])\[\(temp\.u32 & 0xF\) \* 16\]\)\)"
)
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
STFS = re.compile(
    rb"(\btemp\.f32 = float\((?:ctx\.)?f[0-9]+\.f64\);" + NL + rb")"
    rb"REX_STORE_U32\((" + GPR + rb"\.u32 \+ (?:-?[0-9]+|" + GPR + rb"\.u32)), temp\.u32\);"
)
STORE_SIDES = [
    (side, re.compile(
        rb"(?m)^([ \t]*)(for \(size_t i = 0; i < " + limit + rb"; i\+\+\)" +
        NL + rb"REX_STORE_U8\(" + addr + rb", (" + VR + rb")\.u8\[" + lane + rb"\]\);)[ \t]*(?=\r?$)"
    ))
    for side, limit, addr, lane in (
        (b"true", rb"\(16 - \(ea & 0xF\)\)", rb"ea \+ i", rb"15 - i"),
        (b"false", rb"\(ea & 0xF\)", rb"ea - i - 1", rb"i"),
    )
]


def partial_store(m, side):
    # Keep the byte loop for non-RAM addresses. Prefixing it with 'else'
    # also prevents matching it again on a second pass.
    return (m[1] + b"{ if (wtno::vmx::DirectVectorStore(ea)) wtno::vmx::StorePartial<" +
            side + b">(REX_RAW_ADDR(ea), ea, " + m[3] + b".u8); else " + m[2] + b" }")

# Match a plain read/compare/back edge only. For a countdown to zero
# require the same nonzero value for a longer streak before waiting.
NEXT = NL + rb"(?://[^\r\n]*" + NL + rb")?"
POLL = re.compile(
    rb"(?m)^[ \t]*(?P<label>loc_[0-9A-Fa-f]{8}):(?P<body>" + NEXT +
    rb"(?P<reg>" + GPR + rb")\.u64 = REX_LOAD_U32\((?P<addr>(?P<base>" +
    GPR + rb")\.u32 \+ -?[0-9]+)\);" + NEXT +
    rb"(?P<cr>(?:ctx\.)?cr[0-7])\.compare<u?int32_t>\((?P=reg)\.[su]32, (?P<imm>-?[0-9]+), (?:ctx\.)?xer\);" +
    NEXT + rb")if \((?P<ne>!?)(?P=cr)\.eq\) goto (?P=label);[ \t]*(?=\r?$)"
)


def replace_poll(m):
    if m["reg"].split(b".")[-1] == m["base"].split(b".")[-1]:
        return m[0]  # linked traversal, not a fixed address
    countdown = bool(m["ne"])
    if countdown and m["imm"] != b"0":
        return m[0]
    value = m["reg"] + b".u32"
    progress = [b"\t\tif (wtnoPrevious != " + value + b") {",
                b"\t\t\twtnoPrevious = " + value + b";",
                b"\t\t\twtnoSpins = 0;",
                b"\t\t}"] if countdown else []
    eol = b"\r\n" if b"\r\n" in m["body"] else b"\n"
    # A block after the original label avoids crossing an initialization
    # from another goto. The loop always runs the original load and compare.
    return eol.join([
        m["label"] + b": {",
        b"\tunsigned wtnoSpins = 0;",
        *([b"\tuint32_t wtnoPrevious = 0;"] if countdown else []),
        b"\tfor (;;) {" + m["body"] + b"if (" + (b"" if countdown else b"!") + m["cr"] + b".eq) break;",
        *progress,
        b"\t\tif (++wtnoSpins == %d) {" % (1024 if countdown else 256),
        b"\t\t\twtnoSpins = 0;",
        b"\t\t\tconst uint32_t wtnoAddr = " + m["addr"] + b";",
        b"\t\t\tif (wtnoAddr < 0x7F000000u || (wtnoAddr >= 0x80000000u && wtnoAddr < 0xA0000000u))",
        b"\t\t\t\twtno::vmx::WaitOnWord(REX_RAW_ADDR(wtnoAddr), " + m["reg"] + b".u32);",
        b"\t\t}",
        b"\t}",
        b"}",
    ])


# Only ReXGlue's two typed stwcx./stdcx. forms. The helper takes expected
# by value: a failed store-conditional must not update the guest reservation.
CAS = re.compile(
    rb"__sync_bool_compare_and_swap\(reinterpret_cast<uint(32|64)_t\*>\(REX_RAW_ADDR\(ea\)\), "
    rb"((?:ctx\.)?reserved\.s\1), (__builtin_bswap\1\(" + GPR + rb"\.s\1\))\)"
)

# A leaf can keep repeated uses of volatile ABI registers in locals until
# it exits. Do not change stack/thread pointers, CR state or memory accesses.
PROLOGUE = re.compile(rb"^DEFINE_REX_FUNC\(sub_[0-9a-fA-F]{8}\) *\{\r?\n[ \t]*REX_FUNC_PROLOGUE\(\);\r?\n")
CLOSE = re.compile(rb"(?m)^}(?=\r?$)")
LABEL = re.compile(rb"(?m)^(loc_[0-9A-Fa-f]{8}):")
BACK = re.compile(rb"\bgoto (loc_[0-9A-Fa-f]{8});")
ABI_REG = re.compile(rb"\bctx\.(r(?:[3-9]|10|12)|f(?:[0-9]|1[0-3])|v(?:[0-9]|1[0-3]))\b")
UNSAFE = re.compile(
    rb"\bctx\b(?!\.)|REX_(?!(?:LOAD_U(?:8|16|32|64)|STORE_U(?:8|16|32|64)|RAW_ADDR)\()"
    rb"|setjmp|longjmp|ppc_trap|SEH_|__sync_|__atomic_|asm\b|throw\b|catch\b|#"
    rb"|wtno_(?:leaf|reg|loop)|wtno::vmx::(?:DelayHint|WaitOnWord|StoreConditional|AddBE32|ExchangeBE32)"
)
EXIT = re.compile(rb"\breturn;")


def localize_leaf(part, counts):
    if b"goto loc_" not in part or b"ctx." not in part or len(part) > 65536:
        return part
    start = PROLOGUE.match(part)
    if not start:
        return part
    end = CLOSE.search(part, start.end())
    if not end:
        return part
    body = part[start.end():end.start()]
    if (UNSAFE.search(body) or body.count(b"{") != body.count(b"}") or
            body.count(b"return") != len(EXIT.findall(body)) or
            body.count(b"return;") > 8 or b"// return;" in body):
        return part
    labels = {m[1]: m.end() for m in LABEL.finditer(body)}
    ranges = [(labels[m[1]], m.start()) for m in BACK.finditer(body)
              if m[1] in labels and labels[m[1]] < m.start()]
    if not ranges:
        return part
    # Use a single span even for nested loops. Bound register pressure and
    # avoid expanding tiny leaf bodies without repeated context accesses.
    span = body[min(i for i, _ in ranges):max(j for _, j in ranges)]
    uses = Counter(ABI_REG.findall(span))
    regs = [reg for reg, n in uses.most_common(12) if n >= 2]
    if not regs:
        return part
    eol = b"\r\n" if part[start.end()-2:start.end()] == b"\r\n" else b"\n"
    loads = b"".join(b"\tauto wtno_reg_" + r + b" = ctx." + r + b";" + eol for r in regs)
    stores = b" ".join(b"ctx." + r + b" = wtno_reg_" + r + b";" for r in regs)
    body = ABI_REG.sub(lambda m: b"wtno_reg_" + m[1] if m[1] in regs else m[0], body)
    # A block also works for conditional returns. Preserve fall-through exits.
    body = EXIT.sub(b"{ " + stores + b" return; }", body)
    counts["leaf_loops"] += 1
    counts["leaf_registers"] += len(regs)
    return part[:start.end()] + loads + body + b"\t" + stores + eol + part[end.start():]


def optimize_guest(data, counts):
    def partial(m):
        side = b"true" if m[2] == b"L" else b"false"
        return b"wtno::vmx::Partial<" + side + b">(" + m[1] + b", temp.u32)"

    def shift(m):
        signed = b"true" if m[2] == b"s32" else b"false"
        return (b"wtno::vmx::ShiftRight<" + signed + b">(" + m[1] + b".u8, " +
                m[3] + b".u8, " + m[4] + b".u8);")

    if b"__sync_bool_compare_and_swap" in data or b"compare_exchange_strong" in data:
        data = interlocked(data, counts)
        if b"__sync_bool_compare_and_swap" in data:
            data, n = CAS.subn(rb"wtno::vmx::StoreConditional(reinterpret_cast<uint\1_t*>(REX_RAW_ADDR(ea)), \2, \3)", data)
            counts["store_conditional"] += n
    if b"simde_mm_perm_epi8_(" in data:
        data, n = PERM_ONE.subn(rb"wtno::vmx::PermuteOne(\1, \2)", data)
        counts["perm_one"] += n
    if b"&VectorMask" in data:
        data, n = PARTIAL.subn(partial, data)
        counts["partial"] += n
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
    if b"temp.f32 = float(" in data:
        data, n = STFS.subn(rb"\1wtno::vmx::StoreBEFloat(REX_RAW_ADDR(\2), temp.f32);", data)
        counts["store_float"] += n
    if b"for (size_t i = 0; i < " in data:
        for side, pattern in STORE_SIDES:
            data, n = pattern.subn(lambda m: partial_store(m, side), data)
            counts["store_partial"] += n
    return data


def optimize(data, counts):
    data = optimize_guest(vector_formats(data, counts), counts)

    def poll(m):
        replacement = replace_poll(m)
        if replacement != m[0]:
            counts["poll_zero" if m["ne"] else "poll_word"] += 1
        return replacement

    def helper(m):
        counts[m[1].decode()] += 1
        return b"wtno::vmx::" + HELPERS[m[1]] + b"("

    if b"rex::ppc::simde_mm_" in data:
        data = HELPER.sub(helper, data)
    if b"VectorMaskL" in data:
        data, n = REVERSE.subn(rb"wtno::vmx::Reverse(\1)", data)
        counts["reverse"] += n
    if b"// db16cyc" in data or b"goto loc_" in data:
        # Only change waits inside known generated functions.
        # D3D already has a native wait hook. Never double its backoff.
        parts = FUNCTION.split(data)
        for i in range(1, len(parts)):
            if not parts[i].startswith(b"DEFINE_REX_FUNC(sub_82E8FC50)"):
                parts[i], n = HINT.subn(rb"\1\2\twtno::vmx::DelayHint();\2", parts[i])
                counts["delay"] += n
                if b".eq) goto loc_" in parts[i] and b"REX_LOAD_U32" in parts[i]:
                    parts[i] = POLL.sub(poll, parts[i])
                parts[i] = localize_leaf(parts[i], counts)
                parts[i] = optimize_loops(parts[i], counts)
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
