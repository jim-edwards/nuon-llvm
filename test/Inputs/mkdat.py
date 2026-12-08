#!/usr/bin/env python3
"""Test files for nuon-datatool.

  mkdat.py files            alpha.bin (100 bytes), beta.raw (2048),
                            gamma.dat (5000), d1.bin (1), e-x y.txt (3000)
  mkdat.py project <out>    a DataTool project (.lst) of those five, gamma.dat
                            and e-x y.txt not aligned, block size 1024
  mkdat.py check <dat> <block size> <name:offset>...
                            checks that each file is at its offset and that
                            the rest of the data file is zeros
"""
import struct
import sys

FILES = [('alpha.bin', 100), ('beta.raw', 2048), ('gamma.dat', 5000),
         ('d1.bin', 1), ('e-x y.txt', 3000)]


def content(k, size):
    return bytes((i * 7 + k * 31 + 1) & 0xFF for i in range(size))


if sys.argv[1] == 'files':
    for k, (n, size) in enumerate(FILES):
        open(n, 'wb').write(content(k, size))
elif sys.argv[1] == 'project':
    def s200(t):
        return t.encode() + bytes(200 - len(t))
    entries = b''
    for n, size in FILES:
        aligned = n not in ('gamma.dat', 'e-x y.txt')
        entries += (struct.pack('<iii', aligned, size, 0) + n.encode() +
                    bytes(244 - len(n)))
    open(sys.argv[2], 'wb').write(
        b'NUONDATATOOLLIST' + struct.pack('<i', 1024) + s200('C:\\') +
        s200('C:\\NUON\\NUON.DAT') + struct.pack('<i', len(FILES)) + entries)
elif sys.argv[1] == 'check':
    d = open(sys.argv[2], 'rb').read()
    bs = int(sys.argv[3])
    used = set()
    ok = len(d) % bs == 0
    for arg in sys.argv[4:]:
        n, off = arg.rsplit(':', 1)
        off = int(off)
        s = open(n, 'rb').read()
        ok &= d[off:off + len(s)] == s
        used.update(range(off, off + len(s)))
    zeros = all(d[i] == 0 for i in range(len(d)) if i not in used)
    print('size %d %s' % (len(d), 'good' if ok and zeros else 'BAD'))
