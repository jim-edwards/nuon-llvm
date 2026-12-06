#!/usr/bin/env python3
"""Relink programs linked by the VM Labs linker with nuon-ld and compare.

Each line of the log is a directory and a vmld command line, tab separated,
as written by this vmld wrapper placed ahead of the real vmld on the PATH:

    #!/bin/bash
    printf '%s\\t' "$PWD" "$@" >> "$VMLD_LOG"; printf '\\n' >> "$VMLD_LOG"
    exec "$VMLABS/bin/linux/vmld" "$@"

Building the NUON SDK samples (or any project) with the wrapper records every
link. This script runs nuon-ld with the same options in the same directory,
writing <output>.nuon, and compares each section's load and run addresses,
size and contents, and the values of the global symbols, with vmld's output.

usage: nuon-link-compare.py --tools DIR log
"""
import argparse
import os
import struct
import subprocess
import sys


def read_coff(path):
    d = open(path, "rb").read()
    _, nscns, _, symptr, nsyms, opthdr, _ = struct.unpack(">HHIIIHH", d[:20])
    sections = {}
    off = 20 + opthdr
    for _ in range(nscns):
        (name, paddr, vaddr, size, scnptr, _, _, _, _,
         _) = struct.unpack(">8sIIIIIIIII", d[off:off + 44])
        name = name.split(b"\0")[0].decode("latin-1")
        if size:
            sections[name] = (paddr, vaddr, size,
                              d[scnptr:scnptr + size] if scnptr else None)
        off += 44
    symbols = {}
    strtab = symptr + 18 * nsyms
    i = 0
    while i < nsyms:
        o = symptr + 18 * i
        raw, value, scnum, _, sclass, naux = struct.unpack(">8sIhHBB", d[o:o + 18])
        if raw[:4] == b"\0\0\0\0":
            s = strtab + struct.unpack(">I", raw[4:])[0]
            name = d[s:d.index(b"\0", s)].decode("latin-1")
        else:
            name = raw.split(b"\0")[0].decode("latin-1")
        if sclass == 2 and scnum != 0:
            symbols[name] = value
        i += 1 + naux
    return sections, symbols


def compare(a, b):
    """Returns a list of differences between two executables."""
    (sa, ya), (sb, yb) = read_coff(a), read_coff(b)
    diffs = []
    for name in list(sa) + [n for n in sb if n not in sa]:
        if name not in sa or name not in sb:
            diffs.append("section %s only in %s" % (name, a if name in sa else b))
            continue
        x, y = sa[name], sb[name]
        if x[:3] != y[:3]:
            diffs.append("section %s: load %08x/%08x run %08x/%08x size %x/%x"
                         % ((name,) + tuple(v for p in zip(x[:3], y[:3]) for v in p)))
        elif (x[3] or b"\0" * x[2]) != (y[3] or b"\0" * y[2]):
            diffs.append("section %s: contents differ" % name)
    for name in ya:
        if name in yb and ya[name] != yb[name]:
            diffs.append("symbol %s: %08x/%08x" % (name, ya[name], yb[name]))
    return diffs


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--tools", required=True, help="directory with nuon-ld")
    ap.add_argument("log")
    args = ap.parse_args()
    nuon_ld = os.path.join(os.path.abspath(args.tools), "nuon-ld")
    same = total = 0
    for line in open(args.log).read().splitlines():
        parts = line.rstrip("\t").split("\t")
        if len(parts) < 2:
            continue
        directory, vmld_args = parts[0], parts[1:]
        i = vmld_args.index("-o")
        out = vmld_args[i + 1]
        vmld_args[i + 1] = out + ".nuon"
        total += 1
        r = subprocess.run([nuon_ld] + vmld_args, cwd=directory,
                           capture_output=True, text=True, errors="replace")
        name = os.path.join(directory, out)
        if r.returncode:
            print("%s: nuon-ld failed\n%s" % (name, r.stderr.strip()))
            continue
        diffs = compare(name, name + ".nuon")
        if diffs:
            print("%s: %d differences" % (name, len(diffs)))
            for d in diffs[:20]:
                print("   " + d)
        else:
            same += 1
            print("%s: identical" % name)
    print("%d of %d links identical" % (same, total))
    return 0 if same == total else 1


if __name__ == "__main__":
    sys.exit(main())
