#!/usr/bin/env python3
"""Talks to the linkboot monitor on a NUON: load code, call it, read memory.

    python3 host/linkboot.py [--port PORT] version
    python3 host/linkboot.py [--port PORT] run payload.o|payload.elf [ARG]
    python3 host/linkboot.py [--port PORT] load payload.o|payload.elf
    python3 host/linkboot.py [--port PORT] call ADDR [ARG]
    python3 host/linkboot.py [--port PORT] read ADDR LEN
    python3 host/linkboot.py [--port PORT] cache

PORT is the adapter's "Nuon tty0" serial port (the default: found by its
name), or tcp:N for nuance-cli --tty N.

The monitor asks the BIOS for memory for loaded code and says where
(`version` shows it; --area overrides it). The VM Labs BIOS gives programs
no system RAM, only main bus DRAM, so on a player the answer is 0 and the
default area below is used: system RAM that the C library's heap could
reach but linkboot does not use. An object file (.o) is linked there with
nuon-llvm's clang (on PATH, or --clang), entry point `lb_entry`; an ELF
file must already be linked inside it.

The area is used as eight slots of 64 KB, a different one for each call
the monitor has made, so that new code is not run from stale instruction
cache lines left by earlier code at the same address. `cache` resets the
caches as crt0 does instead; it is untested on hardware.

`load` writes the file contents of each loadable ELF segment at its load
address; it does not clear .bss. `run` loads, then calls the entry point as
long entry(long tty, long arg) and prints what the code writes to the tty
until it returns. See docs/linkboot.md for the protocol.

Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
"""
import argparse
import base64
import os
import select
import socket
import struct
import subprocess
import sys
import tempfile
import termios
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nuonlink_ports  # noqa: E402

PROTOCOL = "LB1"
BLOCK = 256          # bytes per W command; the monitor takes up to 288
SLOT = 0x10000       # the load area is used in slots of this size
DEFAULT_AREA = (0x80600000, 0x80000)   # when the BIOS gave the monitor none
TIMEOUT = 60.0       # the tty receives about 60 bytes a second
WRITE_TIMEOUT = 30.0 # a W block takes about 7 s
WRITE_TRIES = 3


def crc16(data):
    """CRC-16/CCITT-FALSE, as the monitor computes it."""
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


class Link:
    """A line-oriented connection to the monitor."""

    def __init__(self, port):
        if port.startswith("tcp:"):
            self.sock = socket.create_connection(("127.0.0.1", int(port[4:])))
            self.fd = self.sock.fileno()
        else:
            self.sock = None
            self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY)
            attrs = termios.tcgetattr(self.fd)
            attrs[0] = 0                                   # iflag
            attrs[1] = 0                                   # oflag
            attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
            attrs[3] = 0                                   # lflag: raw, no echo
            attrs[6][termios.VMIN] = 0
            attrs[6][termios.VTIME] = 0
            termios.tcsetattr(self.fd, termios.TCSANOW, attrs)
        self.pending = b""

    def send(self, line):
        data = (line + "\n").encode()
        while data:
            n = os.write(self.fd, data)
            data = data[n:]

    def lines(self, timeout):
        """Yields lines from the monitor until timeout seconds pass with none."""
        while True:
            while b"\n" in self.pending:
                line, self.pending = self.pending.split(b"\n", 1)
                yield line.rstrip(b"\r").decode(errors="replace")
            ready, _, _ = select.select([self.fd], [], [], timeout)
            if not ready:
                return
            chunk = os.read(self.fd, 4096)
            if not chunk:
                return
            self.pending += chunk

    def expect(self, prefixes, timeout=TIMEOUT, echo=False):
        """Returns the first line starting with one of prefixes; prints others."""
        for line in self.lines(timeout):
            if line.startswith(prefixes):
                return line
            if line.startswith("ER "):
                raise SystemExit("monitor: " + line[3:])
            if echo and not line.startswith(PROTOCOL + " ready"):
                print(line, flush=True)
        raise SystemExit("no answer from the monitor (is linkboot running?)")


def find_port():
    port = nuonlink_ports.ports().get("Nuon tty0")
    if not port:
        raise SystemExit("no nuonlink adapter found; give --port")
    return port


def version(link):
    """The monitor's version line, its load area (address, size) and how
    many calls it has made."""
    link.send("\x18V")   # Ctrl-X drops anything half sent before
    line = link.expect(PROTOCOL + " linkboot")
    words = line.split()
    area, calls = (0, 0), 0
    if "area" in words:
        i = words.index("area")
        area = (int(words[i + 1], 16), int(words[i + 2], 16))
    if "calls" in words:
        calls = int(words[words.index("calls") + 1])
    return line, area, calls


def link_object(clang, obj, base):
    """Links an object file at base; returns the ELF file's path."""
    out = os.path.join(tempfile.mkdtemp(prefix="linkboot-"), "payload.elf")
    cmd = [clang, "--target=nuon", "-nostartfiles", "-Wl,--elf", "-Wl,-B,0x%08x" % base,
           "-Wl,-e,_lb_entry", obj, "-o", out]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        raise SystemExit("linking failed:\n" + r.stdout + r.stderr)
    return out


def write(link, addr, data):
    for off in range(0, len(data), BLOCK):
        block = data[off:off + BLOCK]
        a = addr + off
        b64 = base64.b64encode(block).decode().rstrip("=")
        # A byte lost on the tty loses the block or its answer, now and
        # then; writing a block twice does no harm, so send it again.
        for attempt in range(WRITE_TRIES):
            link.send("\x18W %08x %s %04x" % (a, b64, crc16(block)))
            try:
                reply = link.expect("OK ", timeout=WRITE_TIMEOUT)
                # a late answer to an earlier try of the block before
                while int(reply.split()[1], 16) < a:
                    reply = link.expect("OK ", timeout=WRITE_TIMEOUT)
                break
            except SystemExit as e:
                if attempt == WRITE_TRIES - 1:
                    raise
                print("\n  %08x: %s; sending it again" % (a, e), file=sys.stderr, flush=True)
        if int(reply.split()[1], 16) != a:
            raise SystemExit("monitor acknowledged the wrong block: " + reply)
        print("\r  %08x  %d of %d bytes" % (a, off + len(block), len(data)), end="",
              file=sys.stderr, flush=True)
    print(file=sys.stderr)


def read(link, addr, length):
    out = b""
    while length > 0:
        n = min(length, BLOCK)
        link.send("R %08x %x" % (addr, n))
        _, a, b64, crc = link.expect("D ").split()
        data = base64.b64decode(b64 + "=" * (-len(b64) % 4))
        if int(a, 16) != addr or len(data) != n or crc16(data) != int(crc, 16):
            raise SystemExit("bad read reply at %08x" % addr)
        out += data
        addr += n
        length -= n
    return out


def call(link, addr, arg):
    link.send("C %08x %08x" % (addr, arg))
    link.expect("GO ")
    rc = link.expect("RC ", timeout=1e9, echo=True)
    return int(rc.split()[1], 16)


def elf_segments(path):
    """[(load address, bytes)] of the ELF file's loadable segments, and the entry."""
    with open(path, "rb") as f:
        elf = f.read()
    if elf[:4] != b"\x7fELF" or elf[4] != 1 or elf[5] != 2:
        raise SystemExit(path + ": not a 32-bit big-endian ELF file")
    entry, phoff = struct.unpack_from(">II", elf, 24)
    phentsize, phnum = struct.unpack_from(">HH", elf, 42)
    segs = []
    for i in range(phnum):
        p_type, offset, _vaddr, paddr, filesz = struct.unpack_from(">IIIII", elf, phoff + i * phentsize)
        if p_type == 1 and filesz:
            segs.append((paddr, elf[offset:offset + filesz]))
    return segs, entry


def load(link, path):
    segs, entry = elf_segments(path)
    for addr, data in segs:
        write(link, addr, data)
    return entry


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--port", help="serial port or tcp:N (default: the adapter's tty0 port)")
    ap.add_argument("--verify", action="store_true", help="read back what was loaded")
    ap.add_argument("--clang", default="clang", help="nuon-llvm's clang, for linking .o files")
    ap.add_argument("--area", help="load area ADDR:SIZE (hex), instead of the monitor's")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("version")
    p = sub.add_parser("load"); p.add_argument("file")
    p = sub.add_parser("run"); p.add_argument("file"); p.add_argument("arg", nargs="?", default="0")
    p = sub.add_parser("call"); p.add_argument("addr"); p.add_argument("arg", nargs="?", default="0")
    p = sub.add_parser("read"); p.add_argument("addr"); p.add_argument("len")
    sub.add_parser("cache")
    args = ap.parse_args()

    link = Link(args.port or find_port())
    line, area, calls = version(link)
    print(line, file=sys.stderr)
    if args.area:
        a, n = args.area.split(":")
        area = (int(a, 16), int(n, 16))
    elif not area[0]:
        area = DEFAULT_AREA
        print("the BIOS gave the monitor no memory; using %08x-%08x" % (
            area[0], area[0] + area[1]), file=sys.stderr)
    if args.cmd == "version":
        return 0
    if args.cmd == "cache":
        link.send("I")
        print(link.expect("OK caches"), file=sys.stderr)
        return 0
    if args.cmd == "read":
        data = read(link, int(args.addr, 16), int(args.len, 0))
        for off in range(0, len(data), 16):
            print("%08x  %s" % (int(args.addr, 16) + off, data[off:off + 16].hex(" ")))
        return 0
    if args.cmd in ("load", "run"):
        elf = args.file
        lo, hi = area[0], area[0] + area[1]
        if elf.endswith(".o"):
            slots = max(1, area[1] // SLOT)
            lo = area[0] + (calls % slots) * SLOT
            hi = min(lo + SLOT, area[0] + area[1])
            elf = link_object(args.clang, elf, lo)
        for addr, data in elf_segments(elf)[0]:
            if not lo <= addr <= addr + len(data) <= hi:
                raise SystemExit("%s: %08x-%08x is outside %08x-%08x" % (
                    args.file, addr, addr + len(data), lo, hi))
        start = time.time()
        entry = load(link, elf)
        print("loaded in %.1f s, entry %08x" % (time.time() - start, entry), file=sys.stderr)
        if args.verify:
            for addr, data in elf_segments(elf)[0]:
                if read(link, addr, len(data)) != data:
                    raise SystemExit("verify failed at %08x" % addr)
            print("verified", file=sys.stderr)
        if args.cmd == "load":
            return 0
        addr = entry
    else:
        addr = int(args.addr, 16)
    rc = call(link, addr, int(args.arg, 0))
    print("returned %08x" % rc, file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
