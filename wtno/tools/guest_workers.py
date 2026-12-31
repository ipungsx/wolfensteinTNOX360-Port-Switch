"""Local transforms for ReXGlue v0.10.0 statements in the Switch build mirror.

The loop and interlocked passes follow the ideas in Renut NX's loop_locals,
flush_hoist and interlocked tools. Require the emitted operations themselves,
including their register dependencies. No WTNO function addresses are inferred.
"""
from collections import Counter
import re

REG = rb"(?:ctx\.)?r[0-9]+"
# Between PPC operations allow the disassembly comments, but no instructions.
GAP = rb"\r?\n[ \t]*(?://[^\r\n]*\r?\n[ \t]*)*"
ATOMIC = re.compile(
    rb"(?m)^(?P<label>loc_[0-9A-Fa-f]{8}):" + GAP +
    rb"ea = (?P<ptr>" + REG + rb")\.u32;" + GAP +
    rb"(?P<res>(?:ctx\.)?reserved)\.u32 = \*\(uint32_t\*\)REX_RAW_ADDR\(ea\);" + GAP +
    rb"(?P<old>" + REG + rb")\.u64 = __builtin_bswap32\((?P=res)\.u32\);" + GAP +
    rb"(?:(?P<math>(?P<dst>" + REG + rb")\.(?P<field>[us]64) = "
    rb"(?P<x>" + REG + rb")\.(?P=field) \+ (?P<y>-?[0-9]+|" + REG + rb"\.(?P=field));)" + GAP + rb")?"
    rb"ea = (?P=ptr)\.u32;" + GAP +
    rb"(?P<cr>(?:ctx\.)?cr0)\.lt = 0;" + GAP +
    rb"(?P=cr)\.gt = 0;" + GAP +
    rb"(?P=cr)\.eq = __sync_bool_compare_and_swap\(reinterpret_cast<uint32_t\*>\(REX_RAW_ADDR\(ea\)\), "
    rb"(?P=res)\.s32, __builtin_bswap32\((?P<src>" + REG + rb")\.s32\)\);" + GAP +
    rb"(?P=cr)\.so = (?P<xer>(?:ctx\.)?xer)\.so;" + GAP +
    rb"if \(!(?P=cr)\.eq\) goto (?P=label);[ \t]*(?=\r?$)"
)

ATOMIC_V10 = re.compile(
    rb"(?m)^(?P<label>loc_[0-9A-Fa-f]{8}):" + GAP +
    rb"(?P<lock>(?P<msr_r>" + REG + rb")\.u64 = REX_CHECK_GLOBAL_LOCK\(\);" + GAP +
    rb"ctx\.msr = \((?P<msr_src>" + REG + rb")\.u32 & 0x8020\) \| \(ctx\.msr & ~0x8020\);" + GAP +
    rb"REX_ENTER_GLOBAL_LOCK\(\);" + GAP + rb")?"
    rb"ea = (?P<ptr>" + REG + rb")\.u32;" + GAP +
    rb"reserved_address = ea;" + GAP +
    rb"(?P<res>(?:ctx\.)?reserved)\.u32 = \*\(uint32_t\*\)REX_RAW_ADDR\(ea\);" + GAP +
    rb"(?P<old>" + REG + rb")\.u64 = __builtin_bswap32\((?P=res)\.u32\);" + GAP +
    rb"(?:(?P<math>(?P<dst>" + REG + rb")\.(?P<field>[us]64) = "
    rb"(?P<x>" + REG + rb")\.(?P=field) \+ (?P<y>-?[0-9]+|" + REG + rb"\.(?P=field));)" + GAP + rb")?"
    rb"ea = (?P=ptr)\.u32;" + GAP +
    rb"(?P<cr>(?:ctx\.)?cr0)\.lt = 0;" + GAP +
    rb"(?P=cr)\.gt = 0;" + GAP +
    rb"(?P=cr)\.eq = reserved_address == ea && reinterpret_cast<std::atomic<uint32_t>\*>\(REX_RAW_ADDR\(ea\)\)->compare_exchange_strong\("
    rb"(?P=res)\.u32, __builtin_bswap32\((?P<src>" + REG + rb")\.u32\), std::memory_order_acq_rel, std::memory_order_acquire\);" + GAP +
    rb"reserved_address = ~uint64_t\(0\);" + GAP +
    rb"(?P<unlock>ctx\.msr = \((?P=msr_r)\.u32 & 0x8020\) \| \(ctx\.msr & ~0x8020\);" + GAP +
    rb"REX_LEAVE_GLOBAL_LOCK\(\);" + GAP + rb")?"
    rb"if \(!(?P=cr)\.eq\) goto (?P=label);[ \t]*(?=\r?$)"
)


def _replace_interlocked(m, counts, v10):
    # The address, increment/exchange value must be loop invariant.
    # A failed attempt may otherwise change the next attempt's inputs.
    if v10 and bool(m["lock"]) != bool(m["unlock"]):
        return m[0]
    name = lambda r: r.removeprefix(b"ctx.")
    old, src, ptr = m["old"], m["src"], m["ptr"]
    if name(ptr) in (name(old), name(src)):
        return m[0]
    if v10 and m["lock"] and name(m["msr_r"]) in (name(ptr), name(src), name(m["msr_src"])):
        return m[0]
    if m["math"]:
        if m["dst"] != src:
            return m[0]
        if m["field"] == b"s64":
            if m["x"] != old or not re.fullmatch(rb"-?[0-9]+", m["y"]):
                return m[0]
            delta = b"uint32_t(" + m["y"] + b")"
        else:
            if not m["y"].endswith(b".u64"):
                return m[0]
            left, right = m["x"], m["y"][:-4]
            if old not in (left, right):
                return m[0]
            add = right if left == old else left
            if name(add) in (name(old), name(src)):
                return m[0]
            if v10 and m["lock"] and name(m["msr_r"]) == name(add):
                return m[0]
            delta = add + b".u32"
        op = b"wtno::vmx::AddBE32"
        counts["interlocked_add"] += 1
    else:
        if name(src) == name(old):
            return m[0]
        op, delta = b"wtno::vmx::ExchangeBE32", src + b".u32"
        counts["interlocked_exchange"] += 1
    # Replay the exact register writeback from the successful iteration,
    # including the full 64-bit sum and the raw, pre-swap reservation.
    nl = b"\r\n\t" if b"\r\n" in m[0] else b"\n\t"
    cr = m["cr"]
    lines = [m["label"] + b":"]
    if v10 and m["lock"]:
        lines.extend([
            m["msr_r"] + b".u64 = REX_CHECK_GLOBAL_LOCK();",
            b"ctx.msr = (" + m["msr_src"] + b".u32 & 0x8020) | (ctx.msr & ~0x8020);",
            b"REX_ENTER_GLOBAL_LOCK();",
        ])
    lines.extend([
        b"ea = " + ptr + b".u32;",
        m["res"] + b".u32 = " + op + b"(reinterpret_cast<uint32_t*>(REX_RAW_ADDR(ea)), " + delta + b");",
        old + b".u64 = __builtin_bswap32(" + m["res"] + b".u32);",
        *([m["math"]] if m["math"] else []),
        cr + b".lt = 0;", cr + b".gt = 0;", cr + b".eq = 1;",
    ])
    if v10:
        lines.append(b"reserved_address = ~uint64_t(0);")
        if m["unlock"]:
            lines.extend([
                b"ctx.msr = (" + m["msr_r"] + b".u32 & 0x8020) | (ctx.msr & ~0x8020);",
                b"REX_LEAVE_GLOBAL_LOCK();",
            ])
    else:
        lines.append(cr + b".so = " + m["xer"] + b".so;")
    return nl.join(lines)


def interlocked(data, counts):
    if b"__sync_bool_compare_and_swap" in data:
        data = ATOMIC.sub(lambda m: _replace_interlocked(m, counts, False), data)
    if b"compare_exchange_strong" in data:
        data = ATOMIC_V10.sub(lambda m: _replace_interlocked(m, counts, True), data)
    return data


# Only a single straight-line body ending in a conditional back edge.
# The external label stays in place, outside the local variable scope.
LOOP = re.compile(
    rb"(?m)^(?P<label>loc_[0-9A-Fa-f]{8}):[ \t]*(?P<nl>\r?\n)"
    rb"(?P<body>(?:[ \t][^\r\n]*\r?\n){1,160}?)"
    rb"[ \t]*if \((?P<test>!?(?:ctx\.)?(?:cr[0-7]\.(?:eq|gt|lt|so|un)|"
    rb"(?:ctr|r[0-9]+)\.[us](?:32|64) (?:!=|==) 0))\) goto (?P=label);[ \t]*(?=\r?$)"
)
REGISTER = re.compile(rb"\bctx\.(r(?:[3-9]|10|12)|f(?:[0-9]|1[0-3])|v(?:[0-9]|1[0-3]))\b")
WIDE_USE = re.compile(rb"\bctx\.(?:([rf]\d+)\.[suf]64|(v\d+)\.u8(?!\s*\[))\b")
FLUSH = re.compile(rb"(?m)^[ \t]*ctx\.fpscr\.((?:en|dis)ableFlushMode)\(\);[ \t]*\r?\n")
EXCLUDE = re.compile(
    rb"[{}#]|\b(?:goto|return|if|while|for|break|continue|switch|asm|throw|case|default|try|catch)\b"
    rb"|\bctx\b(?!\.)|\bfpscr\b|\b\w+[ \t]*:(?!:)|\bwtno_loop_"
    rb"|\bREX_(?!(?:LOAD_U(?:8|16|32|64)|STORE_U(?:8|16|32|64)|RAW_ADDR)\()"
    rb"|__sync|__atomic|__imp__|setjmp|longjmp|ppc_trap|SEH_|wtno::vmx::(?:Wait|Delay|StoreConditional|AddBE|ExchangeBE)"
)
# Reject unknown calls even if they take no explicit context argument.
CALL = re.compile(rb"([\w.:]+)(?:<[\w:, ]+>)?[ \t]*\(")
PURE = re.compile(
    rb"(?:simde_mm_\w+|rex::ppc::simde_mm_\w+|wtno::vmx::\w+|__builtin_bswap(?:16|32|64)"
    rb"|REX_(?:RAW_ADDR|(?:LOAD|STORE)_U(?:8|16|32|64))|u?int(?:8|16|32|64)_t|double|float"
    rb"|std::(?:fma|sqrt|fabs|isnan)|(?:ctx\.)?cr[0-7]\.compare)"
)


def optimize_loops(part, counts):
    if b"goto loc_" not in part or not part.startswith(b"DEFINE_REX_FUNC(sub_"):
        return part
    if any(k in part for k in (b"setjmp", b"longjmp", b"SEH_", b"REX_ENTER_GLOBAL_LOCK", b"wtno_loop_")):
        return part

    def replace(m):
        body, test, nl = m["body"], m["test"], m["nl"]
        if part.find(b"goto " + m["label"] + b";", m.end()) >= 0:
            return m[0]
        code = re.sub(rb"//[^\r\n]*", b"", body)
        guards = list(FLUSH.finditer(code))
        straight = FLUSH.sub(b"", code)
        if EXCLUDE.search(straight) or any(not PURE.fullmatch(c) for c in CALL.findall(straight)):
            return m[0]
        guard = b""
        if guards:
            # Hoist a single-mode check only if it is the very first
            # operation. Every path, including the final iteration, uses it.
            if code[:guards[0].start()].strip() or any(g[1] != guards[0][1] for g in guards):
                return m[0]
            guard = b"\tctx.fpscr." + guards[0][1] + b"();" + nl
            body = FLUSH.sub(b"", body)
        uses = Counter(REGISTER.findall(straight + test))
        # A whole union copy for a lone lane can force extra loads, inserts
        # and a full writeback. Leave narrow-only uses to the compiler.
        wide = {m[1] or m[2] for m in WIDE_USE.finditer(straight)}
        regs = [r for r, n in uses.most_common() if n >= 2 and r in wide][:8] if b"wtno_reg_" not in part else []
        if not regs and not guard:
            return m[0]
        # Local copies of typed PPC register unions retain the unused high
        # bits of partial writes. No exits or calls can skip the writeback.
        rename = lambda x: b"wtno_loop_" + x[1] if x[1] in regs else x[0]
        loads = b"".join(b"\tauto wtno_loop_" + r + b" = ctx." + r + b";" + nl for r in regs)
        stores = b"".join(b"\tctx." + r + b" = wtno_loop_" + r + b";" + nl for r in regs)
        counts["worker_loops"] += 1
        counts["worker_registers"] += len(regs)
        counts["loop_flush_checks"] += len(guards)
        return (m["label"] + b": {" + nl + guard + loads + b"\tdo {" + nl +
                REGISTER.sub(rename, body) + b"\t} while (" + REGISTER.sub(rename, test) +
                b");" + nl + stores + b"\t}")

    return LOOP.sub(replace, part)


# Vector packing is emitted as a sequence of assignments rather than a
# helper call. Match every lane, register and shift in the v0.10.0 form.
def vector_pattern(lines):
    pattern = rb"(?m)^([ \t]*)" + rb"\r?\n[ \t]*".join(re.escape(line.encode()) for line in lines)
    for key in (b"SRC", b"DST"):
        if key in pattern:
            group = rb"(?P<" + key + rb">(?:ctx\.)?v[0-9]+)"
            first, rest = pattern.split(key, 1)
            pattern = first + group + rest.replace(key, b"(?P=" + key + b")")
    return re.compile(pattern + rb"(?=\r?$)")


def color_lines():
    for i, shift in enumerate((24, 0, 8, 16)):
        v, t = f"SRC.f32[{i}]", f"vTemp.f32[{i}]"
        yield f"vTemp.u32[{i}] = 0x404000FF;"
        yield f"{t} = !({v} >= 3.0f) ? 3.0f : ({v} > {t} ? {t} : {v});"
        op = "|=" if i else "="
        yield f"temp.u32 {op} uint32_t(vTemp.u8[{4*i}]) << {shift};"


def packed_lines():
    yield "vTemp.u32[0] = 0;"
    for i in reversed(range(4)):
        v, bits = f"SRC.f32[{i}]", 10 if i else 2
        lo, hi = f"kPack2101010_Min{bits}", f"kPack2101010_Max{bits}"
        yield f"temp.f32 = {v} < {lo} ? {lo} : ({v} > {hi} ? {hi} : {v});"
        if i == 3:
            yield "vTemp.u32[0] = temp.u32 & 0x3FF;"
        else:
            mask = "0x3FF" if i else "0x3"
            yield f"vTemp.u32[0] |= (temp.u32 & {mask}) << {10*(3-i)};"


def expand_lines(n):
    for i in reversed(range(n)):
        yield f"temp.u32 = SRC.u16[{i}];"
        yield ("vTemp.u32[0] = ((temp.u32 & 0x8000) << 16) | (((temp.u32 & 0x7C00) + 0x1C000) << 13) "
               "| ((temp.u32 & 0x03FF) << 13);")
        yield "if ((temp.u32 & 0x7C00) == 0) vTemp.u32[0] = (temp.u32 & 0x8000) << 16;"
        yield f"DST.u32[{4-n+i}] = vTemp.u32[0];"
    if n == 2:
        yield "DST.f32[1] = 0.0f;"
        yield "DST.f32[0] = 1.0f;"


def compress_lines(n, offset):
    for i in reversed(range(n)):
        v, d = f"SRC.u32[{4-n+i}]", f"DST.u16[{offset+i}]"
        yield f"temp.u32 = ({v}&0x7FFFFFFF);"
        yield f"vTemp.u8[0] = (temp.f32 != temp.f32) || (temp.f32 > 65504.0f) ? 0xFF : (({v}&0x7f800000)>>23);"
        yield f"temp.u16 = vTemp.u8[0] != 0xFF ? (({v}&0x7FE000)>>13) : 0x0;"
        yield (d + " = vTemp.u8[0] != 0xFF ? (vTemp.u8[0] > 0x70 ? (((vTemp.u8[0]-0x70)<<10)+temp.u16) "
               ": (0x71-vTemp.u8[0] > 31 ? 0x0 : ((0x400+temp.u16)>>(0x71-vTemp.u8[0])))) : 0x7FFF;")
        yield f"{d} |= (({v}&0x80000000)>>16);"


COLOR_PACK = vector_pattern(color_lines())
NORM_PACK = vector_pattern(packed_lines())
EXPAND = [(vector_pattern(expand_lines(n)), n) for n in (4, 2)]
COMPRESS = [(vector_pattern(compress_lines(n, off)), n, off)
            for n in (4, 2) for off in range(0, 9-n, 2)]


def vector_formats(data, counts):
    def compress(m):
        # The scalar emitter can read back a partial result when aliased.
        if m["SRC"].removeprefix(b"ctx.") == m["DST"].removeprefix(b"ctx."):
            return m[0]
        counts["pack_half"] += 1
        return (m[1] + b"wtno::vmx::PackHalf<%d>(" % n + m["DST"] + b".u16 + %d, " % off +
                m["SRC"] + b".u32, temp.u32, vTemp.u8[0]);")

    if b"0x404000FF;" in data:
        data, hits = COLOR_PACK.subn(rb"\1temp.u32 = wtno::vmx::PackColor(vTemp.u32, \g<SRC>.f32);", data)
        counts["pack_color"] += hits
    if b"kPack2101010_Min10" in data:
        data, hits = NORM_PACK.subn(
            rb"\1vTemp.u32[0] = wtno::vmx::Pack2101010(\g<SRC>.f32, temp.u32, "
            rb"kPack2101010_Min10, kPack2101010_Max10, kPack2101010_Min2, kPack2101010_Max2);", data)
        counts["pack_2101010"] += hits
    if b"0x1C000) << 13" in data:
        for pattern, n in EXPAND:
            data, hits = pattern.subn(
                rb"\1wtno::vmx::UnpackHalf<%d>(\g<DST>.u32, \g<SRC>.u16, temp.u32, vTemp.u32[0]);" % n, data)
            counts["unpack_half"] += hits
    if b"&0x7FE000)>>13" in data:
        for pattern, n, off in COMPRESS:
            data = pattern.sub(compress, data)
    return data
