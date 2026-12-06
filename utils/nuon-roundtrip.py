#!/usr/bin/env python3
"""Disassemble NUON programs and reassemble them, comparing the bytes.

For each code section of each program (a COFF file, or a signed "Bles"
nuon.run that wraps one), the section is disassembled with llvm-objdump, the
text is reassembled with llvm-mc -nuon-exact-encoding at the same address,
and every packet is compared with the original bytes.

usage: nuon-roundtrip.py --tools DIR [--json OUT] [--keep DIR] program...
"""
import argparse
import collections
import json
import os
import re
import struct
import subprocess
import sys
import tempfile

STYP_TEXT = 0x20


def read_coff(data):
    """Returns (offset of the COFF image, list of sections)."""
    base = 0
    if data[:4] == b"Bles":
        # A signed executable: the COFF image's offset is at 0x52.
        base = struct.unpack(">H", data[0x52:0x54])[0]
    d = data[base:]
    magic, nscns, _, _, _, opthdr, _ = struct.unpack(">HHIIIHH", d[:20])
    if magic not in (0x0120, 0x0121):
        raise ValueError("not a NUON COFF file (magic %04x)" % magic)
    sections = []
    off = 20 + opthdr
    for _ in range(nscns):
        (name, paddr, vaddr, size, scnptr, _, _, _, _,
         flags) = struct.unpack(">8sIIIIIIIII", d[off:off + 44])
        sections.append(dict(name=name.rstrip(b"\0").decode("latin-1"),
                             paddr=paddr, vaddr=vaddr, size=size, flags=flags,
                             data=d[scnptr:scnptr + size] if scnptr else b""))
        off += 44
    return base, sections


def run(args, **kw):
    r = subprocess.run(args, capture_output=True, text=True, **kw)
    if r.returncode:
        raise RuntimeError("%s failed:\n%s" % (args[0], r.stderr[-3000:]))
    return r.stdout


def elf_section(path, name):
    d = open(path, "rb").read()
    shoff, = struct.unpack(">I", d[32:36])
    shentsize, shnum, shstrndx = struct.unpack(">HHH", d[46:52])
    secs = [struct.unpack(">IIIIIIIIII", d[shoff + i * shentsize:shoff + i * shentsize + 40])
            for i in range(shnum)]
    strtab = secs[shstrndx][4]
    for s in secs:
        n = d[strtab + s[0]:d.index(b"\0", strtab + s[0])].decode()
        if n == name:
            return d[s[4]:s[4] + s[5]]
    return None


def disassemble(tools, raw, vaddr, work):
    """Returns a list of (offset, size, text or None) covering the section."""
    with open(os.path.join(work, "raw.bin"), "wb") as f:
        f.write(raw)
    with open(os.path.join(work, "wrap.s"), "w") as f:
        f.write("\t.text\n\t.incbin \"raw.bin\"\n")
    run([os.path.join(tools, "llvm-mc"), "-triple=nuon", "-filetype=obj",
         "-o", "wrap.o", "wrap.s"], cwd=work)
    out = run([os.path.join(tools, "llvm-objdump"), "-d", "-z",
               "--no-show-raw-insn", "--adjust-vma=0x%x" % vaddr, "wrap.o"],
              cwd=work)
    items = []
    for line in out.splitlines():
        m = re.match(r"^\s*([0-9a-f]+):\s*(.*)$", line)
        if m:
            text = m.group(2).strip()
            items.append([int(m.group(1), 16) - vaddr,
                          None if text.startswith("<unknown>") else [text]])
        elif items and items[-1][1] is not None and \
                (line.startswith("\t") or line.startswith("}")):
            items[-1][1].append(line.strip("\n"))
    result = []
    for i, (off, lines) in enumerate(items):
        end = items[i + 1][0] if i + 1 < len(items) else len(raw)
        result.append((off, end - off, "\n".join(lines) if lines else None))
    return result


def shape(text):
    first = text.split("\n")[0].lstrip("{\t ")
    s = re.sub(r"\b(r|v)\d+\b", r"\1", first)
    s = re.sub(r"#-?\$?[0-9a-f]+", "#n", s)
    s = re.sub(r"\$[0-9a-f]{8}", "addr", s)
    return re.sub(r"\s+", " ", s)


def roundtrip_section(tools, sec, work):
    raw = sec["data"]
    vaddr = sec["vaddr"]
    items = disassemble(tools, raw, vaddr, work)
    lines = ["\t.section rt", "\t.origin $%08x" % vaddr]
    for off, size, text in items:
        lines.append("\t.org %d" % off)
        if text is None:
            chunk = raw[off:off + size]
            words = ["$%02x" % b for b in chunk]
            lines.append("\t.dc.b " + ",".join(words))
        else:
            for t in text.split("\n"):
                lines.append(t if t.startswith(("{", "}", "\t")) else "\t" + t)
    lines.append("\t.org %d" % len(raw))
    with open(os.path.join(work, "re.s"), "w") as f:
        f.write("\n".join(lines) + "\n")
    stats = dict(bytes=len(raw), packets=0, unknown_bytes=0, identical=0,
                 different=0, different_shapes=collections.Counter(),
                 examples={}, error=None, markers=collections.Counter())
    for off, size, text in items:
        if text:
            for t in text.split("\n"):
                m = re.match(r"^[{\s]*[a-z_]+\.([lxs])\t", t)
                if m:
                    stats["markers"][m.group(1)] += 1
    try:
        run([os.path.join(tools, "llvm-mc"), "-triple=nuon", "-filetype=obj",
             "-nuon-exact-encoding", "-o", "re.o", "re.s"], cwd=work)
        got = elf_section(os.path.join(work, "re.o"), "rt")
    except RuntimeError as e:
        stats["error"] = str(e).splitlines()[1:6]
        return stats
    for off, size, text in items:
        if text is None:
            stats["unknown_bytes"] += size
            continue
        stats["packets"] += 1
        if got[off:off + size] == raw[off:off + size]:
            stats["identical"] += 1
        else:
            stats["different"] += 1
            k = shape(text)
            stats["different_shapes"][k] += 1
            stats["examples"].setdefault(k, (vaddr + off, raw[off:off + size].hex(),
                                             got[off:off + size].hex(), text))
    stats["bytes_identical"] = got == raw
    return stats


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--tools", required=True, help="directory with llvm-mc and llvm-objdump")
    ap.add_argument("--json", help="write results here")
    ap.add_argument("--all-sections", action="store_true",
                    help="also round-trip sections not marked as code (for "
                         "programs linked into one section of code and data)")
    ap.add_argument("programs", nargs="+")
    args = ap.parse_args()
    args.tools = os.path.abspath(args.tools)
    report = {}
    for path in args.programs:
        name = os.path.basename(path)
        data = open(path, "rb").read()
        try:
            _, sections = read_coff(data)
        except ValueError as e:
            report[name] = dict(error=str(e))
            continue
        res = []
        for sec in sections:
            if not sec["data"]:
                continue
            if not (sec["flags"] & STYP_TEXT) and not args.all_sections:
                continue
            with tempfile.TemporaryDirectory() as work:
                st = roundtrip_section(args.tools, sec, work)
            st["section"] = sec["name"]
            st["code_section"] = bool(sec["flags"] & STYP_TEXT)
            st["vaddr"] = sec["vaddr"]
            res.append(st)
            print("%-40s %-8s %08x %8d bytes: %d packets, %d identical, %d different, %d unknown bytes%s"
                  % (name, sec["name"], sec["vaddr"], st["bytes"], st["packets"], st["identical"],
                     st["different"], st["unknown_bytes"], " ERROR" if st["error"] else ""))
        report[name] = dict(sections=res)
    if args.json:
        with open(args.json, "w") as f:
            json.dump(report, f, indent=1, default=lambda o: dict(o))


if __name__ == "__main__":
    main()
