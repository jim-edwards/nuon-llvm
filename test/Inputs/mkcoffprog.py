#!/usr/bin/env python3
"""Write a small linked VM Labs COFF program with mgcc's debugging
information, for the nuon-cof2elf tests.

usage: mkcoffprog.py OUTPUT

It is what mgcc -g and mld would make of prog.c:

     9  typedef struct { int x, y; } point_t;
    10  point_t origin;
    11  int count;
    12
    13  int add(int a)
    14  {
    15      char buf[8];
    16      {
    17          int t = a;
    18          count += t;
    19      }
    20      return count;
    21  }

add is not a leaf (ld_s rz,r29), has 0x20 bytes of locals and saves v3.
"""
import struct
import sys

TEXT, DATA = 0x00200060, 0x00100040
C_AUTO, C_EXT, C_STAT, C_REG, C_MOS, C_STRTAG = 1, 2, 3, 4, 8, 10
C_TPDEF, C_REGPARM, C_BLOCK, C_FCN, C_EOS, C_FILE = 13, 17, 100, 101, 102, 103
T_CHAR, T_INT, T_STRUCT = 2, 4, 8
DT_FCN, DT_ARY = 2, 3

TEXT_ADDR, DATA_ADDR = 0x80010000, 0x80010100

code = bytes.fromhex(
    "d11d"          # ld_s rz,r29
    "161f"          # sub #16,r31
    "97fcbc10"      # st_v v7,(r31)
    "5bdf88000001161f"  # { mv_s r31,r30; sub #$30,r31 } (ext 1, then 16)
    "97ecbc10")     # st_v v3,(r31)
code += bytes.fromhex("8000") * 8  # the body (pads)
code += b"\x81\x00" * ((0x40 - len(code)) // 2)
data = bytes(12)


class Syms:
    def __init__(self):
        self.out = []
        self.strtab = b""

    def index(self):
        return len(self.out)

    def add(self, name, value, scn, typ, cls, aux=None):
        n = name.encode()
        if len(n) <= 8:
            raw = n.ljust(8, b"\0")
        else:
            raw = struct.pack(">II", 0, 4 + len(self.strtab))
            self.strtab += n + b"\0"
        self.out.append(raw + struct.pack(">IhHBB", value, scn, typ, cls,
                                          1 if aux is not None else 0))
        if aux is not None:
            self.out.append(aux.ljust(18, b"\0"))


def aux(tag=0, misc=0, ptr=0, end=0, dims=None):
    a = struct.pack(">II", tag, misc)
    if dims is not None:
        a += struct.pack(">4H", *(dims + [0] * (4 - len(dims))))
    else:
        a += struct.pack(">II", ptr, end)
    return a


def lnsz(line=0, size=0, tag=0, end=0):
    return struct.pack(">IHHII", tag, line, size, 0, end)


s = Syms()
fname = b"prog.c"
s.out.append(b".file\0\0\0" + struct.pack(">IhHBB", 0, -2, 0, C_FILE, 1))
s.out.append(fname.ljust(18, b"\0"))
tag = s.index()
s.add(".1fake", 0, -2, T_STRUCT, C_STRTAG, lnsz(size=8, end=tag + 6))
s.add("_x", 0, -1, T_INT, C_MOS)
s.add("_y", 4, -1, T_INT, C_MOS)
s.add(".eos", 8, -1, 0, C_EOS, lnsz(size=8, tag=tag))
s.add("_point_t", 0, -2, T_STRUCT, C_TPDEF, lnsz(size=8, tag=tag))
s.add("_origin", DATA_ADDR, 2, T_STRUCT, C_EXT, lnsz(size=8, tag=tag))
s.add("_count", DATA_ADDR + 8, 2, T_INT, C_EXT)

LINE_PTR = None  # filled in below
fn = s.index()
fn_aux_at = len(s.out) + 1
s.add("_add", TEXT_ADDR, 1, DT_FCN << 4 | T_INT, C_EXT, aux(misc=len(code)))
s.add(".bf", TEXT_ADDR, 1, 0, C_FCN, lnsz(line=14))
s.add("_a", 15, -1, T_INT, C_REGPARM)
s.add("_buf", 0xFFFFFFF8, -1, DT_ARY << 4 | T_CHAR, C_AUTO, aux(misc=8, dims=[8]))
s.add(".bb", TEXT_ADDR + 0x14, 1, 0, C_BLOCK, lnsz(line=3))
s.add("_t", 12, -1, T_INT, C_REG)
s.add(".eb", TEXT_ADDR + 0x1c, 1, 0, C_BLOCK, lnsz(line=6))
s.add(".ef", TEXT_ADDR + 0x1e, 1, 0, C_FCN, lnsz(line=8))

# Line numbers, relative to the .bf's line 14: the function, then 17, 18, 20.
lines = struct.pack(">IIH", fn, 0, 1)
for addr, rel in ((TEXT_ADDR + 0x14, 4), (TEXT_ADDR + 0x18, 5),
                  (TEXT_ADDR + 0x1c, 7)):
    lines += struct.pack(">IIH", addr, rel, 1)

header_size = 20 + 8 + 2 * 44
text_ptr = header_size
data_ptr = text_ptr + len(code)
line_ptr = data_ptr + len(data)
sym_ptr = line_ptr + len(lines)
# the function's auxiliary entry points at its line numbers
s.out[fn_aux_at] = aux(misc=len(code), ptr=line_ptr).ljust(18, b"\0")

out = struct.pack(">HHIIIHH", 0x0120, 2, 0, sym_ptr, len(s.out), 8, 0x4006)
out += struct.pack(">II", TEXT_ADDR, 3)
for name, addr, size, ptr, lptr, nl, flags in (
        (b"text", TEXT_ADDR, len(code), text_ptr, line_ptr, len(lines) // 10, TEXT),
        (b"data", DATA_ADDR, len(data), data_ptr, 0, 0, DATA)):
    out += name.ljust(8, b"\0") + struct.pack(">IIIIIIIII", addr, addr, size, ptr,
                                               0, lptr, 0, nl, flags)
out += code + data + lines + b"".join(s.out)
out += struct.pack(">I", 4 + len(s.strtab)) + s.strtab
open(sys.argv[1], "wb").write(out)
