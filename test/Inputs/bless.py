#!/usr/bin/env python3
"""Independent checks for nuon-blessdriver, nuon-blessdisk and nuon-hash-image.

usage: bless.py mkcoff OUT SYMPTR SIZE   write a COFF-like file whose f_symptr
                                         (the big-endian word at offset 8) and
                                         size are as given
       bless.py driver FILE              recompute FILE.bless and report
       bless.py disk COFF                recompute COFF.bless (reads ./nuon.dat
                                         if present) and report
       bless.py hash IMAGE               recompute IMAGE.hash and report

The "driver"/"disk"/"hash" modes reimplement the SDK's blessdriver, blessdisk
and hash-image from scratch and compare the result with the tool's output
file, printing what they find for FileCheck.
"""
import hashlib
import os
import struct
import sys

DVD_SECTOR_SIZE = 0x800
HASH_BLOCK_SIZE = 0x20000
APP_BLESS_LEN = 0x70
APP_SIG_LEN = 0x400


def mkcoff(out, symptr, size):
    d = bytearray(bytes((i * 37 + 3) & 0xff for i in range(size)))
    # a plausible COFF header; only f_symptr (offset 8) matters to blessdisk
    d[0:2] = struct.pack(">H", 0x0120)   # magic
    d[2:4] = struct.pack(">H", 2)        # nscns
    d[8:12] = struct.pack(">I", symptr)  # f_symptr
    open(out, "wb").write(d)


def driver(path):
    data = open(path, "rb").read()
    want = b"Bles" + b"\x00\x02" + hashlib.md5(data).digest() + b"\x00" * 10
    got = open(path + ".bless", "rb").read()
    print("length %d" % len(got))
    print("blessing %s" % ("good" if got == want else "BAD"))


def disk(path):
    coff = open(path, "rb").read()
    total = len(coff)
    dat_sectors = 0
    if os.path.exists("nuon.dat"):
        datsize = os.path.getsize("nuon.dat")
        total += datsize
        dat_sectors = (datsize + DVD_SECTOR_SIZE - 1) // DVD_SECTOR_SIZE
    total += APP_BLESS_LEN + APP_SIG_LEN
    num_hashes = ((total + HASH_BLOCK_SIZE - 1) // HASH_BLOCK_SIZE) * 16
    total += num_hashes
    total += HASH_BLOCK_SIZE - 1
    num_hashes = total // HASH_BLOCK_SIZE

    symptr = struct.unpack(">I", coff[8:12])[0]
    digest = hashlib.md5(coff[:symptr]).digest()

    bless = bytearray(APP_BLESS_LEN)
    bless[0:4] = b"Bles"
    bless[5] = 1
    bless[0x20:0x30] = digest
    bless[0x50:0x54] = struct.pack(">I", APP_BLESS_LEN + num_hashes * 16 + APP_SIG_LEN)
    bless[0x5c:0x60] = struct.pack(">I", APP_BLESS_LEN)
    bless[0x60:0x64] = struct.pack(">I", num_hashes * 16)
    if dat_sectors > 0:
        bless[0x64:0x68] = struct.pack(">I", dat_sectors)
    want = bytes(bless) + b"\x00" * (num_hashes * 16) + b"\x00" * APP_SIG_LEN

    got = open(path + ".bless", "rb").read()
    print("length %d numHashes %d" % (len(got), num_hashes))
    print("blessing %s" % ("good" if got == want else "BAD"))


def hash_image(path):
    data = open(path, "rb").read()
    want = b""
    pos = 0
    while True:
        want += hashlib.md5(data[pos:pos + HASH_BLOCK_SIZE]).digest()
        pos += HASH_BLOCK_SIZE
        if pos >= len(data):
            break
    got = open(path + ".hash", "rb").read()
    print("hashes %d" % (len(got) // 16))
    print("hashlist %s" % ("good" if got == want else "BAD"))


cmd = sys.argv[1]
if cmd == "mkcoff":
    mkcoff(sys.argv[2], int(sys.argv[3], 0), int(sys.argv[4], 0))
elif cmd == "driver":
    driver(sys.argv[2])
elif cmd == "disk":
    disk(sys.argv[2])
elif cmd == "hash":
    hash_image(sys.argv[2])
else:
    sys.exit("unknown command " + cmd)
