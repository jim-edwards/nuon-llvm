#!/usr/bin/env python3
"""ElGamal test keys and signature checks for the nuon-makeapp tests.

usage: elgamal.py key KEYRING
       elgamal.py verify APP KEYRING

"key" writes a GnuPG secret keyring holding one unprotected 512-bit ElGamal
signing key, "nuon-llvm Test Key", made from a fixed seed. "verify" checks a
signed program (.app): its blessing, and that the signature verifies with
the key, printing what it finds.
"""
import hashlib
import random
import struct
import sys

MD5_PREFIX = bytes.fromhex("3020300c06082a864886f70d020505000410")


def is_prime(n, rng):
    if n < 2 or n % 2 == 0:
        return n == 2
    d, r = n - 1, 0
    while d % 2 == 0:
        d, r = d // 2, r + 1
    for _ in range(32):
        x = pow(rng.randrange(2, n - 1), d, n)
        if x in (1, n - 1):
            continue
        for _ in range(r - 1):
            x = pow(x, 2, n)
            if x == n - 1:
                break
        else:
            return False
    return True


def mpi(v):
    bits = v.bit_length()
    return struct.pack(">H", bits) + v.to_bytes((bits + 7) // 8, "big")


def read_mpi(b, pos):
    bits = struct.unpack(">H", b[pos:pos + 2])[0]
    n = (bits + 7) // 8
    return int.from_bytes(b[pos + 2:pos + 2 + n], "big"), pos + 2 + n


def packet(tag, body):
    return bytes([0x80 | (tag << 2) | 1]) + struct.pack(">H", len(body)) + body


def make_key(path):
    rng = random.Random(1999)
    while True:
        p = rng.getrandbits(512) | (1 << 511) | 1
        if is_prime(p, rng):
            break
    g = 3
    x = rng.randrange(2, p - 2)
    y = pow(g, x, p)
    public = bytes([4]) + struct.pack(">I", 946684800) + bytes([20]) + \
        mpi(p) + mpi(g) + mpi(y)
    secret = mpi(x)
    body = public + bytes([0]) + secret + \
        struct.pack(">H", sum(secret) & 0xffff)
    open(path, "wb").write(packet(5, body) +
                           packet(13, b"nuon-llvm Test Key"))


def key_of(path):
    d = open(path, "rb").read()
    body = d[3:3 + struct.unpack(">H", d[1:3])[0]]
    pos = 6
    p, pos = read_mpi(body, pos)
    g, pos = read_mpi(body, pos)
    y, pos = read_mpi(body, pos)
    fp = hashlib.sha1(bytes([0x99]) + struct.pack(">H", pos) +
                      body[:pos]).digest()
    return p, g, y, fp[12:]


def verify(app, keyring):
    p, g, y, keyid = key_of(keyring)
    d = open(app, "rb").read()
    bless, prog = d[:0x70], d[0x470:]
    print("magic %s version %d type %d sizes %x %x" % (
        bless[:4].decode(), struct.unpack(">H", bless[4:6])[0], bless[6],
        struct.unpack(">I", bless[0x50:0x54])[0],
        struct.unpack(">I", bless[0x5c:0x60])[0]))
    # The digest: headers, then text and data sections in table order.
    nsec, opt = struct.unpack(">H", prog[2:4])[0], \
        struct.unpack(">H", prog[16:18])[0]
    hdr = 20 + opt + 44 * nsec
    h = hashlib.md5(prog[:hdr])
    for i in range(nsec):
        s = prog[20 + opt + 44 * i:20 + opt + 44 * i + 44]
        size, ptr, flags = struct.unpack(">I", s[16:20])[0], \
            struct.unpack(">I", s[20:24])[0], struct.unpack(">I", s[40:44])[0]
        if flags & 0x60:
            h.update(prog[ptr:ptr + size])
    print("digest %s" % ("good" if h.digest() == bless[0x40:0x50] else "BAD"))
    sig = d[0x70:]
    assert sig[0] == 0x89
    body = sig[3:3 + struct.unpack(">H", sig[1:3])[0]]
    ver, hlen, cls, time = body[0], body[1], body[2], body[3:7]
    print("signature version %d class %d key %s algorithm %d hash %d" % (
        ver, cls, "test" if body[7:15] == keyid else body[7:15].hex(),
        body[15], body[16]))
    digest = hashlib.md5(bless + bytes([cls]) + time).digest()
    r, pos = read_mpi(body, 19)
    s, pos = read_mpi(body, pos)
    frame_len = (p.bit_length() + 7) // 8
    frame = b"\0\1" + b"\xff" * (frame_len - 3 - len(MD5_PREFIX) - 16) + \
        b"\0" + MD5_PREFIX + digest
    m = int.from_bytes(frame, "big")
    good = body[17:19] == digest[:2] and 0 < r < p and \
        pow(g, m, p) == (pow(y, r, p) * pow(r, s, p)) % p
    print("signature %s" % ("good" if good else "BAD"))
    print("padding %s" % ("zero" if set(d[0x70 + 3 + len(body):0x470]) <= {0}
                          else "NOT ZERO"))


if sys.argv[1] == "key":
    make_key(sys.argv[2])
else:
    verify(sys.argv[2], sys.argv[3])
