#!/usr/bin/env python3
"""Writes the BMP (or raw) test inputs of test/gfx: mkbmp.py <case> <output>.

The pixels come from a fixed linear congruential generator, so every
platform writes the same bytes.
"""
import struct
import sys


class Rand:
    def __init__(self, seed):
        self.s = seed & 0xFFFFFFFF

    def next(self, n):
        self.s = (self.s * 1103515245 + 12345) & 0xFFFFFFFF
        return (self.s >> 8) % n

    def color(self):
        return (self.next(256), self.next(256), self.next(256))


def bmp(w, h, rows, bpp=24, palette=None):
    """rows: top row first; (r, g, b) or palette indices."""
    data = []
    for row in reversed(rows):
        if bpp == 24:
            b = b''.join(bytes((p[2], p[1], p[0])) for p in row)
        elif bpp == 8:
            b = bytes(row)
        else:
            b = bytes((row[i] << 4) | (row[i + 1] if i + 1 < w else 0)
                      for i in range(0, w, 2))
        data.append(b + b'\0' * (-len(b) % 4))
    data = b''.join(data)
    pal = b''.join(bytes((c[2], c[1], c[0], 0)) for c in palette or [])
    off = 54 + len(pal)
    return (b'BM' + struct.pack('<IHHI', off + len(data), 0, 0, off) +
            struct.pack('<IiiHHIIiiII', 40, w, h, 1, bpp, 0, len(data),
                        2834, 2834, len(palette or []), 0) + pal + data)


def picture(w, h, colors, seed, runs=True, extra=None):
    """Runs of colours picked from a palette of `colors` random ones."""
    r = Rand(seed)
    pal = [r.color() for _ in range(colors)] + (extra or [])
    rows = []
    for y in range(h):
        row, c = [], pal[r.next(len(pal))]
        for x in range(w):
            if not runs or r.next(10) < 3:
                c = pal[r.next(len(pal))]
            row.append(c)
        rows.append(row)
    return rows


def case(name):
    if name == 'many':        # 32x32, more colours than 8 bits hold
        return bmp(32, 32, picture(32, 32, 1000, 1, runs=False))
    if name == 'some':        # 32x32, 100 colours
        return bmp(32, 32, picture(32, 32, 100, 2))
    if name == 'few':         # 16x16, 10 colours
        return bmp(16, 16, picture(16, 16, 10, 3))
    if name == 'big':         # 64x64, too many pixels for 8 bits
        return bmp(64, 64, picture(64, 64, 3000, 4, runs=False))
    if name == 'trans':       # 32x32 with black and magenta areas
        return bmp(32, 32, picture(32, 32, 60, 5,
                                   extra=[(0, 0, 0)] * 20 + [(255, 0, 255)] * 20))
    if name == 'wide':        # 256x8
        return bmp(256, 8, picture(256, 8, 40, 6))
    if name == 'narrow':      # 2x16: a texture too narrow to hold pixels
        return bmp(2, 16, picture(2, 16, 30, 7, runs=False))
    if name == 'image':       # 240x30, not a power of two
        return bmp(240, 30, picture(240, 30, 500, 8))
    if name == 'odd':         # 30x32: not a power of two
        return bmp(30, 32, picture(30, 32, 5, 9))
    if name == 'huge':        # 128x64: too big for a texture
        return bmp(128, 64, picture(128, 64, 5, 10))
    if name in ('pal8', 'pal4'):
        bits = 8 if name == 'pal8' else 4
        r = Rand(11)
        pal = [r.color() for _ in range(1 << bits)]
        rows = [[r.next(20 if bits == 8 else 16) for x in range(16)]
                for y in range(16)]
        return bmp(16, 16, rows, bits, pal)
    if name == 'raw':         # 4096 RGB pixels for rgb2ycrcb
        r = Rand(12)
        return bytes(r.next(256) for _ in range(3 * 4096))
    if name == 'rawa':        # 256 RGBA pixels
        r = Rand(13)
        return bytes(r.next(256) for _ in range(4 * 256))
    if name == 'photo':       # 20x12, 24-bit, for rgb2ycrcb -bmp
        return bmp(20, 12, picture(20, 12, 200, 14, runs=False))
    if name in ('tim16', 'tim8'):  # PlayStation TIM files
        r = Rand(15)
        if name == 'tim16':
            img = bytes(r.next(256) for _ in range(2 * 8 * 3))
            return (struct.pack('<II', 0x10, 2) +
                    struct.pack('<IHHHH', 12 + len(img), 0, 0, 8, 3) + img)
        clut = bytes(r.next(256) for _ in range(512))
        img = bytes(r.next(256) for _ in range(8 * 4))
        return (struct.pack('<II', 0x10, 9) +
                struct.pack('<IHHHH', 12 + len(clut), 0, 0, 256, 1) + clut +
                struct.pack('<IHHHH', 12 + len(img), 0, 0, 4, 4) + img)
    if name.startswith('tfn-'):  # TFN files naming a.MBM, b.MBM, c.MBM
        return {
            'tfn-order': '#\t\n#\tM3DL TextureFileName ascii file\nFILE=obj\n'
                         '#tex_used\nTEXNUM=3\n2,c.MBM\n0,a.MBM\n1,b.MBM\n',
            'tfn-short': 'FILE=short\nTEXNUM=3\n0,a.MBM\n1,b.MBM\n',
            'tfn-missing': 'FILE=miss\nTEXNUM=2\n0,a.MBM\n1,nope.MBM\n',
            'tfn-nofile': 'TEXNUM=1\n0,a.MBM\n',
            'tfn-multi': 'FILE=multi\nTEXNUM=2\n0,a.MBM\n1,m.MBM\n',
        }[name].encode()
    raise SystemExit('unknown case ' + name)


if __name__ == '__main__':
    with open(sys.argv[2], 'wb') as f:
        f.write(case(sys.argv[1]))
