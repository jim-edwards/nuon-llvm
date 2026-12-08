#!/usr/bin/env python3
"""Write a small VM Labs COFF program for the coffpack tests.

usage: mkcoff.py CASE OUTPUT

Each case is a list of sections (name, load address, run address, size,
flags, whether the file holds contents). Section k's contents are bytes
(16 * k + i) | 1, so that each section's bytes can be told apart.
"""
import struct
import sys

TEXT, DATA, BSS = 0x00200060, 0x00100040, 0x00100080

CASES = {
    # Close sections merge; gaps are filled with zeros.
    "gap32": [("a", 0x1000, 0x1000, 0x10, TEXT, 1),
              ("b", 0x1030, 0x1030, 0x10, DATA, 1)],
    "gap33": [("a", 0x1000, 0x1000, 0x10, TEXT, 1),
              ("b", 0x1031, 0x1031, 0x10, DATA, 1)],
    # Sorted by load address; the run address does not matter.
    "unsorted": [("c", 0x1040, 0x9000, 0x4, TEXT, 1),
                 ("a", 0x1000, 0x1000, 0x4, DATA, 1),
                 ("b", 0x1020, 0x1020, 0x4, DATA, 1)],
    # A section without contents between two keeps them apart...
    "bss-between": [("a", 0x1000, 0x1000, 0x10, TEXT, 1),
                    ("n", 0x1010, 0x1010, 0x20, BSS, 0),
                    ("b", 0x1030, 0x1030, 0x10, DATA, 1)],
    # ...even an empty one; but one at the same address as the next
    # section comes after it if it comes first in the table.
    "empty-between": [("a", 0x1000, 0x1000, 0x10, TEXT, 1),
                      ("n", 0x1010, 0x1010, 0, BSS, 0),
                      ("b", 0x1020, 0x1020, 0x10, DATA, 1)],
    "empty-tie-before": [("a", 0x1000, 0x1000, 0x10, TEXT, 1),
                         ("n", 0x1020, 0x1020, 0, BSS, 0),
                         ("b", 0x1020, 0x1020, 0x10, DATA, 1)],
    "empty-tie-after": [("a", 0x1000, 0x1000, 0x10, TEXT, 1),
                        ("b", 0x1020, 0x1020, 0x10, DATA, 1),
                        ("n", 0x1020, 0x1020, 0, BSS, 0)],
    # Only text and data sections are copied, whatever the file holds.
    "flags": [("a", 0x1000, 0x1000, 0x10, TEXT, 1),
              ("b", 0x1010, 0x1010, 0x10, 0x0, 1),
              ("c", 0x1020, 0x1020, 0x10, DATA, 1)],
    # Overlaps: the later section wins, and a merged section ends where its
    # last section does.
    "overlap": [("a", 0x1000, 0x1000, 0x10, TEXT, 1),
                ("b", 0x1008, 0x1008, 0x10, DATA, 1)],
    "contained": [("a", 0x1000, 0x1000, 0x20, TEXT, 1),
                  ("b", 0x1008, 0x1008, 0x8, DATA, 1)],
    "tie": [("x", 0x1000, 0x1000, 0x4, TEXT, 1),
            ("y", 0x1000, 0x1000, 0x8, DATA, 1)],
    # A data section that is empty (but has a file position), or has no
    # contents in the file.
    "empty-data": [("a", 0x1000, 0x1000, 0x10, TEXT, 1),
                   ("z", 0x1010, 0x1010, 0, DATA, 1)],
    "no-contents": [("a", 0x1000, 0x1000, 0x10, TEXT, 1),
                    ("b", 0x1010, 0x1010, 0x10, DATA, 0)],
}


def build(secs):
    opt = bytes.fromhex("8001000000000003")
    ptr = 20 + len(opt) + 44 * len(secs)
    table = data = b""
    for k, (name, paddr, vaddr, size, flags, has) in enumerate(secs):
        scnptr = 0
        if has:
            scnptr = ptr
            ptr += size
            data += bytes(((16 * k + i) & 0xff) | 1 for i in range(size))
        table += struct.pack(">8sIIIIIIIII", name.encode().ljust(8, b"\0"),
                             paddr, vaddr, size, scnptr, 0, 0, 0, 0, flags)
    return struct.pack(">HHIIIHH", 0x120, len(secs), 0x11223344, 0x1234, 0,
                       len(opt), 0x4006) + opt + table + data


def main():
    case, out = sys.argv[1], sys.argv[2]
    if case == "reversed-data":
        # The contents stored in the file in the opposite order to the table.
        d = bytearray(build(CASES["gap32"]))
        t = 28 + 44 * 2
        a, b = d[t:t + 16], d[t + 16:t + 32]
        d[t:t + 32] = b + a
        d[28 + 20:28 + 24] = struct.pack(">I", t + 16)
        d[28 + 44 + 20:28 + 44 + 24] = struct.pack(">I", t)
        open(out, "wb").write(d)
        return
    open(out, "wb").write(build(CASES[case]))


main()
