#!/usr/bin/env python3
"""Exercises the HAL link with payload/hlecho.c running on the player:
sends bytes on the adapter's debug link port, checks the echo, and
reports the rate.

    python3 host/hltest.py [--bytes N]

Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
"""
import argparse
import os
import random
import select
import sys
import termios
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nuonlink_ports  # noqa: E402


def open_raw(path):
    fd = os.open(path, os.O_RDWR | os.O_NOCTTY)
    attrs = termios.tcgetattr(fd)
    attrs[0] = attrs[1] = attrs[3] = 0
    attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
    attrs[6][termios.VMIN] = 0
    attrs[6][termios.VTIME] = 0
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    return fd


def read_until(fd, n, timeout):
    data = b""
    end = time.time() + timeout
    while len(data) < n and time.time() < end:
        if select.select([fd], [], [], 0.2)[0]:
            data += os.read(fd, 65536)
    return data


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--bytes", type=int, default=4000)
    ap.add_argument("--wait", type=float, default=120, help="seconds to wait for the greeting")
    ap.add_argument("--save", help="write what was sent and echoed to SAVE.sent and SAVE.got")
    args = ap.parse_args()
    port = nuonlink_ports.ports().get("Nuon debug link")
    if not port:
        raise SystemExit("no adapter")
    fd = open_raw(port)
    read_until(fd, 1 << 20, 0.5)    # drop what an earlier run left
    hello = b"hlecho: HAL link up\n"
    got = read_until(fd, len(hello), args.wait)
    print("greeting:", got)
    if hello not in got:
        return 1
    n = args.bytes & ~1
    payload = bytes(random.choice(range(32, 127)) for _ in range(n))
    start = time.time()
    os.write(fd, payload)       # the adapter holds 4 KB
    echo = read_until(fd, n, 120)
    took = time.time() - start
    os.write(fd, b"\x04\x04")
    ok = echo == payload
    if args.save:
        with open(args.save + ".sent", "wb") as f:
            f.write(payload)
        with open(args.save + ".got", "wb") as f:
            f.write(echo)
    print("echoed %d of %d bytes in %.2f s: %.0f bytes/s each way, %s" % (
        len(echo), n, took, len(echo) / took if took else 0, "match" if ok else "MISMATCH"))
    if not ok:
        for i, (a, b) in enumerate(zip(echo, payload)):
            if a != b:
                print("first difference at %d: got %02x, sent %02x" % (i, a, b))
                break
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
