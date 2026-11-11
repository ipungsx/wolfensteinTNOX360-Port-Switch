#!/usr/bin/env python3
"""Extract a Wolfenstein: The New Order (Xbox 360) disc image into the folder the NRO reads.

    python3 wtno/tools/stage_sd.py "Wolfenstein - The New Order (Disc 1).iso" -o game
    python3 wtno/tools/stage_sd.py "... (Disc 2).iso" -o game        (and so on for Discs 3 and 4)

Each disc goes to <out>/discN (N read from its dvdN.discid), never merged with the others: the same names
(base/gameresources.resources, virtualtextures/_vmtr.pages, ...) hold different data on each disc. Skips $SystemUpdate,
AvatarAssetPack and nxeart, checks default.xex against the four retail ones, and can be stopped and run again (it
resumes partial files). Copy <out> to sdmc:/switch/wtno-nx/game/.

The images are XGD3 (the game partition starts at 0x2080000); the file system is XDVDFS.
"""
import argparse, hashlib, os, struct, sys

XGD_OFFSETS = (0x2080000, 0xFD90000, 0x18300000, 0)  # XGD3, XGD2, XGD1, plain XISO
SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
SKIP = ("$systemupdate/", "avatarassetpack", "nxeart")

# The retail default.xex of each disc (Title ID 425307F5, version 0.0.0.1, 2014-04-16). Their decrypted code is the
# same; only the encryption and the media ID differ.
XEX_SHA256 = {
    1: "40b5b8d29214f1b93aec28c99030404c9571e1ac1db56a47aebebc31eff91151",
    2: "21d38c900496a7ab48e1b2e38e0de466f78d7c7cda449779e7c8f72ef88fa785",
    3: "e940173316b674d6a53a82c4ea99207a3635671ec6acb6bd435c3edd82018121",
    4: "e4cde1e72a51c6e1c277a2454fc9a7e10160fe446a16277475a03ba95848f743",
}


def find_base(f):
    for base in XGD_OFFSETS:
        f.seek(base + 0x10000)
        if f.read(20) == MAGIC:
            return base
    sys.exit("Not an Xbox 360 disc image (no XDVDFS volume found)")


def walk(f, base, sector, size, path, out):
    f.seek(base + sector * SECTOR)
    data = f.read(size)
    seen, stack = set(), [0]
    while stack:
        o = stack.pop()
        if o in seen or o * 4 + 14 > len(data):
            continue
        seen.add(o)
        p = o * 4
        if data[p:p + 2] == b"\xff\xff":
            continue
        left, right, start, length, attrib, nlen = struct.unpack_from("<HHIIBB", data, p)
        name = data[p + 14:p + 14 + nlen].decode("latin-1")
        full = f"{path}/{name}" if path else name
        if attrib & 0x10:
            if length:
                walk(f, base, start, length, full, out)
        else:
            out.append((full, start, length))
        if left:
            stack.append(left)
        if right:
            stack.append(right)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("iso")
    ap.add_argument("-o", "--out", default="game")
    ap.add_argument("--list", action="store_true", help="only list the files")
    a = ap.parse_args()
    if not os.path.isfile(a.iso):
        sys.exit(f"{a.iso}: not found")
    with open(a.iso, "rb") as f:
        base = find_base(f)
        f.seek(base + 0x10000 + 20)
        root, root_size = struct.unpack("<II", f.read(8))
        files = []
        walk(f, base, root, root_size, "", files)
        if a.list:
            for n, _, z in sorted(files):
                print(f"{z:>12} {n}")
            return
        files = [x for x in files if not x[0].lower().startswith(SKIP)]
        names = {n.lower() for n, _, _ in files}
        disc = next((d for d in (1, 2, 3, 4) if f"dvd{d}.discid" in names), 0)
        if not disc or "default.xex" not in names:
            sys.exit("no default.xex or dvdN.discid on this disc: is it Wolfenstein: The New Order?")
        out = os.path.join(a.out, f"disc{disc}")
        print(f"Disc {disc} -> {out}")
        for n, start, length in sorted(files, key=lambda x: x[2]):
            dst = os.path.join(out, *n.split("/"))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            have = os.path.getsize(dst) if os.path.exists(dst) else 0
            if have == length:
                continue
            if have > length:
                have = 0
            f.seek(base + start * SECTOR + have)
            with open(dst, "r+b" if have else "wb") as o:
                o.seek(have)
                left = length - have
                while left:
                    chunk = f.read(min(left, 8 << 20))
                    if not chunk:
                        sys.exit(f"{a.iso}: truncated while reading {n}")
                    o.write(chunk)
                    left -= len(chunk)
            print(f"{length:>12} {n}")
    h = hashlib.sha256(open(os.path.join(out, "default.xex"), "rb").read()).hexdigest()
    if h != XEX_SHA256[disc]:
        print(f"warning: default.xex sha256 {h} is not the retail one of disc {disc}; "
              "wtno/recomp/*.toml may need to be redone for it", file=sys.stderr)
    print(f"Ready: {out} ({len(files)} files). Copy {a.out}/ to sdmc:/switch/wtno-nx/game/")


if __name__ == "__main__":
    main()
