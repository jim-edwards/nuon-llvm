#!/usr/bin/env python3
"""Writes the M3D test models of test/gfx: mkm3d.py <case> <output>.

  all   one polygon of each of the 54 named types, then three that M3DINFO
        skips (no Z-buffer flag, alpha and depth cue together, a
        perspective-corrected one without texture)
  box   a version 2 file, with a bounding box, and two polygons
"""
import struct
import sys

TRI, QUAD = (7 << 3) | 3, (7 << 3) | 4
PC, BIL, TEX, ZBUF, RGB, ALP, DPQ = (1 << b for b in range(7, 14))


class Rand:
    def __init__(self, seed):
        self.s = seed

    def next(self, n):
        self.s = (self.s * 1103515245 + 12345) & 0xFFFFFFFF
        return (self.s >> 8) % n


def poly(r, t, tex):
    n = 3 if (t & 0x7f) == TRI else 4
    d = struct.pack('>HH', t, tex)
    for _ in range(3 * n):
        d += struct.pack('>i', r.next(1 << 24) - (1 << 23))
    if t & (RGB | ALP | DPQ):
        d += bytes(r.next(256) for _ in range(4 * n))
    if t & TEX:
        for _ in range(2 * n):
            d += struct.pack('>h', r.next(65536) - 32768)
    return d


def named_types():
    for base in (TRI, QUAD):
        for mode in (0, ALP, DPQ):
            yield base | ZBUF | RGB | mode
        for pc in (0, PC):
            for bil in (0, BIL):
                for mode in (0, ALP, DPQ):
                    for rgb in (0, RGB):
                        yield base | ZBUF | TEX | pc | bil | mode | rgb


def main(case, out):
    r = Rand(1)
    if case == 'all':
        polys = [poly(r, t, i) for i, t in enumerate(named_types())]
        polys += [poly(r, TRI | RGB, 0), poly(r, QUAD | ZBUF | RGB | ALP | DPQ, 0),
                  poly(r, TRI | ZBUF | RGB | PC, 0)]
        data = struct.pack('>II', 0x4d334410, len(polys)) + b''.join(polys)
    elif case == 'box':
        polys = [poly(r, TRI | ZBUF | RGB | TEX | BIL, 0xfff0),
                 poly(r, QUAD | ZBUF | RGB | DPQ, 3)]
        data = (struct.pack('>II', 0x4d334411, 2) +
                struct.pack('>6i', -0x10000, -2, 3, 0x7fffffff, -0x80000000,
                            0x12345) + b''.join(polys))
    else:
        sys.exit('unknown case ' + case)
    open(out, 'wb').write(data)


if __name__ == '__main__':
    main(*sys.argv[1:3])
