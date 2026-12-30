"""Summarize Switch CPU windows and resolve the reported PC bins with the matching ELF."""
import argparse
from collections import Counter, defaultdict
import os
from pathlib import Path
import re
import shutil
import subprocess

HEADER = re.compile(r"^==== ([\d.]+) s .*?juego ([\d.]+) fps .*?CPU total (\d+)%", re.M)
THREAD = re.compile(r'^-- hilo (\d+) "(.*?)": CPU ([\d.]+)%', re.M)
SAMPLES = re.compile(r"(\d+) muestras, (\d+)% esperando en el kernel")
PC = re.compile(r"([\d.]+)%\s+pc imagen\+(0x[\da-fA-F]+)")


def sections(pattern, data):
    matches = list(pattern.finditer(data))
    for i, match in enumerate(matches):
        end = matches[i + 1].start() if i + 1 < len(matches) else len(data)
        yield match.groups(), data[match.end():end]


def resolve(elf, addresses, tool=None):
    if not elf or not addresses:
        return {}
    name = "aarch64-none-elf-addr2line"
    root = Path(os.getenv("DEVKITPRO", "/opt/devkitpro"))
    exe = tool or shutil.which(name) or root / "devkitA64" / "bin" / name
    # switch_perf.cpp subtracts &_start, which need not be zero in the ELF.
    nm = str(exe).replace("addr2line", "nm")
    if nm == str(exe):
        raise ValueError("expected an addr2line executable with matching nm")
    symbols = subprocess.run([nm, "--defined-only", str(elf)], text=True, capture_output=True,
                             check=True).stdout
    start = re.search(r"^([0-9A-Fa-f]+)\s+\w\s+_start$", symbols, re.M)
    if not start:
        raise ValueError("_start missing from ELF. Use the unstripped binary.")
    base = int(start[1], 16)
    command = [str(exe), "-e", str(elf), "-f", "-C"]
    output = subprocess.run(command, input="".join(hex(base + int(a, 16)) + "\n" for a in addresses),
                            text=True, capture_output=True, check=True)
    lines = output.stdout.splitlines()
    if len(lines) != 2 * len(addresses):
        raise ValueError("unexpected addr2line output")
    return {a: func for a, func in zip(addresses, lines[::2]) if func != "??"}


def summarize(data, last=0, elf=None, tool=None):
    windows = [(float(t), float(fps), int(cpu), body)
               for (t, fps, cpu), body in sections(HEADER, data) if float(t) > 0]
    if not windows or last < 0:
        raise ValueError("expected positive-duration rex_perfil.log windows and --last >= 0")
    windows = windows[-last:]
    duration = sum(w[0] for w in windows)
    cpu_time = sum(t * cpu for t, _, cpu, _ in windows)
    frames = sum(t * fps for t, fps, _, _ in windows)
    print(f"{len(windows)} windows, {duration:g} s, {frames/duration:.2f} FPS, "
          f"CPU {cpu_time/duration:.1f}% (100% = one core)")
    usage = Counter()
    pcs = defaultdict(Counter)
    for t, _, _, body in windows:
        for (tid, name, pct), thread in sections(THREAD, body):
            key = (tid, name)
            usage[key] += float(pct) * t
            samples = SAMPLES.search(thread)
            if not samples:
                continue
            n, waiting = map(int, samples.groups())
            # The SDK reports only the leading PC bins, rounded, excluding kernel waits.
            for percent, addr in PC.findall(thread):
                pcs[key][addr] += n * (1 - waiting / 100) * float(percent) / 100
    addrs = sorted({addr for counts in pcs.values() for addr in counts})
    names = resolve(elf, addrs, tool)
    if not addrs:
        print("No image PC bins. This log cannot identify hot functions.")
    elif not elf:
        print("Pass --elf from the exact NRO build to resolve image offsets.")
    elif not names:
        print("No symbols resolved. Check the unstripped ELF and addr2line.")
    print("Thread CPU     Share   TID    Name / estimated hits in reported PC bins")
    for key, load in usage.most_common():
        if not load:
            continue
        share = 100 * load / cpu_time if cpu_time else 0
        print(f"{load/duration:9.2f}% {share:8.2f}% {key[0]:>6}  {key[1]}")
        by_func = Counter()
        for addr, hits in pcs[key].items():
            by_func[names.get(addr, 'imagen+' + addr)] += hits
        for name, hits in by_func.most_common(8):
            print(f"    ~{hits:7.1f}  {name}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", type=Path)
    parser.add_argument("--last", type=int, default=0, help="last N reporting windows (0 = all)")
    parser.add_argument("--elf", type=Path, help="matching unstripped wtno executable")
    parser.add_argument("--addr2line", help="override devkitA64 addr2line path")
    args = parser.parse_args()
    try:
        summarize(args.profile.read_text(errors="replace"), args.last, args.elf, args.addr2line)
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        parser.error(str(exc))
