#!/usr/bin/env python3
"""Merge or drop gap-leaf entries that the codegen reports as branching outside themselves.
usage: fix_leafs.py leaf.toml codegen.log > new_leaf.toml"""
import re, sys
leaf_path, log_path = sys.argv[1], sys.argv[2]
hdr, ents = [], []
for line in open(leaf_path):
    m = re.match(r"0x([0-9A-F]+) = \{ size = 0x([0-9A-F]+) \}", line)
    if m: ents.append([int(m.group(1), 16), int(m.group(2), 16)])
    elif not ents: hdr.append(line)
ents.sort()
pairs = set()
for line in open(log_path):
    m = re.search(r"to 0x([0-9A-F]+) from 0x([0-9A-F]+)|target 0x([0-9A-F]+) from 0x([0-9A-F]+)", line)
    if m:
        t = int(m.group(1) or m.group(3), 16); s = int(m.group(2) or m.group(4), 16)
        pairs.add((s, t))
def find(a):
    for i, (s, l) in enumerate(ents):
        if s <= a < s + l: return i
    return None
drop, merges = set(), []
for s, t in pairs:
    i = find(s)
    if i is None: continue
    j = find(t)
    if j is not None and j != i and abs(j - i) <= 8: merges.append((min(i, j), max(i, j)))
    else: drop.add(i)
# union merges
parent = list(range(len(ents)))
def root(x):
    while parent[x] != x: x = parent[x]
    return x
for a, b in merges:
    for k in range(a, b + 1): parent[root(k)] = root(a)
groups = {}
for k in range(len(ents)): groups.setdefault(root(k), []).append(k)
out, nd, nm = [], 0, 0
for r, ks in sorted(groups.items()):
    if any(k in drop for k in ks): nd += len(ks); continue
    s = ents[ks[0]][0]; e = max(ents[k][0] + ents[k][1] for k in ks)
    if len(ks) > 1: nm += 1
    out.append((s, e - s))
sys.stdout.write("".join(hdr))
for s, l in out: print(f"0x{s:08X} = {{ size = 0x{l:X} }}")
print(f"{len(ents)} -> {len(out)} entries: {nm} merged groups, {nd} dropped", file=sys.stderr)
