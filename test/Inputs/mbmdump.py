#!/usr/bin/env python3
"""Prints an M3DL texture file (MBM or MBI) for FileCheck: mbmdump.py <file>.
Other files are summarised by their size, CRC-32 and first bytes.

Bitmaps and colour tables are summarised by their size, their first bytes
and a CRC-32 of their contents.
"""
import struct
import sys
import zlib


def main(path):
    d = open(path, 'rb').read()
    if d[:3] != b'MBM':
        # Other files (rgb2ycrcb's output) are summarised as bytes.
        print('bytes %d crc %08x first %s' % (len(d), zlib.crc32(d), d[:16].hex()))
        return
    nt, nb, nc, res = struct.unpack_from('>HHHH', d, 4)
    print('version %02x textures %d bitmaps %d cluts %d reserved %d size %d' %
          (d[3], nt, nb, nc, res, len(d)))
    p = 12
    for t in range(nt):
        pt, lv, w, h = struct.unpack_from('>BBBB', d, p)
        p += 4
        offs = [struct.unpack_from('>II', d, p + 8 * i) for i in range(lv)]
        p += 8 * lv
        print('texture %d type %02x levels %d size %dx%d' % (t, pt, lv, w * 4, h * 4))
        for bo, co in offs:
            print('  level bitmap %x clut %x' % (bo, co))
    # The bitmaps start after the texture table, padded to eight bytes.
    p = (p + 7) & ~7
    for b in range(nb):
        pt, w, h, pad, load = struct.unpack_from('>BBBBI', d, p)
        bpp = {1: 4, 2: 16, 3: 8}.get(pt & 7, 32)
        n = w * 4 * h * 4 * bpp // 8
        px = d[p + 8:p + 8 + n]
        print('bitmap %d at %x type %02x %dx%d load %08x bytes %d crc %08x first %s' %
              (b, p, pt, w * 4, h * 4, load, n, zlib.crc32(px), px[:8].hex()))
        p += 8 + n
    for c in range(nc):
        if p + 8 > len(d):
            print('clut %d at %x missing' % (c, p))
            break
        n, load = struct.unpack_from('>II', d, p)
        cl = d[p + 8:p + 8 + 2 * n]
        print('clut %d at %x colors %d load %08x crc %08x first %s' %
              (c, p, n, load, zlib.crc32(cl), cl[:8].hex()))
        p += 8 + 2 * n
    if p < len(d):
        rest = d[p:]
        print('trailing %d bytes crc %08x' % (len(rest), zlib.crc32(rest)))


if __name__ == '__main__':
    main(sys.argv[1])
