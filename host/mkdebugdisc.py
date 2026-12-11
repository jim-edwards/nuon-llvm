#!/usr/bin/env python3
"""Makes a debug disc: the NUON debug monitor carrying a program, with the
program's data files.

    python3 host/mkdebugdisc.py PROGRAM [--data DIR] [--out DIR] [--iso FILE]

PROGRAM is the program's COFF file (a linked .cof, or its cd_app.cof), or
its NUON.CD, from which the program is taken. The monitor's cd_app.cof
(disc/, `make PROG=nuonmon`) gets the program as one more section (see
payload/monitor.h), and nuon-llvm's nuon-createcd makes NUON.CD of it.
--data copies the files of a directory (the program's disc, say) next to
NUON.CD; a NUON.CD among them is left out. --iso writes an image for a
CD-R, with the padding the N501 needs (burn at 4x).

On the player: A or START runs the program as it is; the debugger
(host/nuondbg.py serve) loads it, stopped at its entry point.

Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
"""
import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(HERE)
MON_PROGRAM = 0x80200000
MON_PROGRAM_END = 0x80740000
PROG_MAGIC = b"NUONPRG1"
HEADER = 64
PAD_FILES = ["AAPAD1", "AAPAD2", "AAPAD3", "ZZPAD1"]   # 100 MB each, see disc/Makefile


def from_rom_disk(data, path):
    """The cd_app.cof inside a NUON.CD (a CreateNuonCD "ROM disk")."""
    if data[:12] != b"NUONROM-DISK":
        return data
    count = struct.unpack_from(">I", data, 16)[0]
    for i in range(count):
        e = 0x20 + 0x20 * i
        name = data[e:e + 16].split(b"\0")[0].decode(errors="replace")
        offset, length = struct.unpack_from(">II", data, e + 16)
        if name.lower() == "cd_app.cof":
            return data[offset:offset + length]
    raise SystemExit(path + ": a NUON.CD without cd_app.cof")


def check_coff(data, path):
    if len(data) < 28 or data[:2] != b"\x01\x20":
        raise SystemExit(path + ": not a NUON COFF file")
    if len(data) > MON_PROGRAM_END - MON_PROGRAM - HEADER:
        raise SystemExit("%s: %d bytes; the monitor takes up to %d" % (
            path, len(data), MON_PROGRAM_END - MON_PROGRAM - HEADER))


def add_section(cof, name, addr, contents):
    """cof (a packed COFF file: headers, then the section contents, nothing
    after) with one more data section."""
    nsec, opt = struct.unpack_from(">H", cof, 2)[0], struct.unpack_from(">H", cof, 16)[0]
    table = 20 + opt
    end_headers = table + 44 * nsec
    for i in range(nsec):
        h = table + 44 * i
        _paddr, _vaddr, _size, scnptr, relptr, lnnoptr, nreloc, nlnno = struct.unpack_from(
            ">8I", cof, h + 8)
        if relptr or lnnoptr or nreloc or nlnno:
            raise SystemExit("the monitor's cd_app.cof is not a packed file")
    out = bytearray(cof[:end_headers])
    out[2:4] = struct.pack(">H", nsec + 1)
    for i in range(nsec):       # contents move down by one header
        h = table + 44 * i
        scnptr = struct.unpack_from(">I", out, h + 20)[0]
        out[h + 20:h + 24] = struct.pack(">I", scnptr + 44)
    contents = bytes(contents) + bytes(-len(contents) % 4)
    data_end = len(cof) + 44
    out += name.encode().ljust(8, b"\0")[:8]
    out += struct.pack(">9I", addr, 0, len(contents), data_end, 0, 0, 0, 0, 0x00100040)
    out += cof[end_headers:]
    out += contents
    out[8:12] = struct.pack(">I", len(out))   # the (empty) symbol table: at the end
    return bytes(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("program", help="the program: COFF file or NUON.CD")
    ap.add_argument("--name", help="shown on the monitor's screen (default: the file's name)")
    ap.add_argument("--data", help="a directory of files to put next to NUON.CD")
    ap.add_argument("--out", default="debugdisc", help="directory for NUON.CD (default debugdisc)")
    ap.add_argument("--iso", help="also write a CD-R image")
    ap.add_argument("--monitor", default=os.path.join(TOP, "build", "nuonmon", "cd_app.cof"),
                    help="the monitor's cd_app.cof")
    ap.add_argument("--createcd", default=shutil.which("nuon-createcd") or os.path.expanduser(
        "~/nuance-playtest/opensdk-work/build/bin/nuon-createcd"), help="nuon-llvm's nuon-createcd")
    args = ap.parse_args()

    with open(args.program, "rb") as f:
        prog = from_rom_disk(f.read(), args.program)
    check_coff(prog, args.program)
    if not os.path.exists(args.monitor):
        raise SystemExit("%s missing: make -C disc PROG=nuonmon" % args.monitor)
    with open(args.monitor, "rb") as f:
        monitor = f.read()

    name = (args.name or os.path.basename(args.program)).encode()[:47]
    header = PROG_MAGIC + struct.pack(">II", len(prog), 0) + name.ljust(48, b"\0")
    cd_app = add_section(monitor, "program", MON_PROGRAM, header + prog)

    os.makedirs(args.out, exist_ok=True)
    work = tempfile.mkdtemp(prefix="mkdebugdisc-")
    with open(os.path.join(work, "cd_app.cof"), "wb") as f:
        f.write(cd_app)
    r = subprocess.run([args.createcd, "cd_app.cof"], cwd=work, capture_output=True, text=True)
    if r.returncode or not os.path.exists(os.path.join(work, "NUON.CD")):
        raise SystemExit("nuon-createcd failed:\n" + r.stdout + r.stderr)
    shutil.copy(os.path.join(work, "NUON.CD"), os.path.join(args.out, "NUON.CD"))
    shutil.copy(os.path.join(work, "cd_app.cof"), os.path.join(args.out, "cd_app.cof"))
    shutil.rmtree(work)
    if args.data:
        for n in sorted(os.listdir(args.data)):
            src = os.path.join(args.data, n)
            if n.upper() != "NUON.CD" and os.path.isfile(src):
                shutil.copy(src, os.path.join(args.out, n))
    print("%s: the monitor with %s (%d bytes)" % (os.path.join(args.out, "NUON.CD"),
                                                  name.decode(), len(prog)))

    if args.iso:
        tree = tempfile.mkdtemp(prefix="mkdebugdisc-iso-")
        for n in os.listdir(args.out):
            if n != "cd_app.cof":
                shutil.copy(os.path.join(args.out, n), os.path.join(tree, n))
        # Without about 300 MB before NUON.CD and some after, the N501
        # ejected the disc (see nuon-probe docs/burning.md).
        for n in PAD_FILES:
            with open(os.path.join(tree, n + ".DAT"), "wb") as f:
                f.write(os.urandom(100 * 1024 * 1024))
        r = subprocess.run(["genisoimage", "-quiet", "-o", args.iso, "-V", "NUON_DEBUG",
                            "-iso-level", "1", tree], capture_output=True, text=True)
        shutil.rmtree(tree)
        if r.returncode:
            raise SystemExit("genisoimage failed:\n" + r.stderr)
        print("%s: burn at 4x" % args.iso)


if __name__ == "__main__":
    sys.exit(main())
