#!/usr/bin/env python3
"""Split a NUON program into assembly source for its code and raw files for
its data, for a matching-decompilation project.

For each section with contents, writes to OUTDIR:

    <section>.s     for code sections: the disassembly, in llama syntax as
                    nuon-llvm's llvm-objdump writes it, at the section's run
                    address, with a label at each of the program's symbols
                    (or a comment, for names that can't be labels). Bytes
                    that aren't instructions are written as .dc.b.
    <section>.bin   for other sections: the bytes.
    layout.json     the sections, in file order: name, kind (code, data or
                    nobits), run address, size and file.

With --code-ranges, sections are instead cut into pieces, the stretches
that look like code (nuondecomp.code_ranges) written as <section>-<offset>.s
and the rest as <section>-<offset>.bin: for programs that keep data in their
code section, or were packed into one section by coffpack. --pieces LAYOUT
takes the pieces from a layout.json written before.

nuon-relink.py assembles these back into the program. With --data-only,
only the data files and layout.json are written: what a project that keeps
its code as source needs from the original program at build time.

With --symbols FILE (lines "address name", # starting a comment), the
names are added as labels where they fall in the code, and an instruction
that uses the address of a known name (a call, a branch, an address loaded)
gets the name in a comment.

usage: nuon-split.py --tools DIR [--data-only] [--code-ranges]
                    [--pieces LAYOUT] [--symbols FILE]... PROGRAM OUTDIR
"""
import argparse
import collections
import json
import os
import re
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nuondecomp as nd  # noqa: E402

LABEL = re.compile(r"^[A-Za-z_][A-Za-z0-9_.]*$")


def section_symbols(coff, sec, start, end):
    """{offset from start: [names]} of the program's symbols in a part of a
    section."""
    out = collections.defaultdict(list)
    for s in coff.symbols:
        if s.secnum == sec.index and s.sclass in (nd.C_EXT, nd.C_STAT,
                                                   nd.C_LABEL):
            if s.name != sec.name and start <= s.value <= end:
                out[s.value - start].append(s.name)
    return out


ADDRESS = re.compile(r"\$([0-9a-f]{8})\b")


def write_code(tools, coff, sec, path, used, start=0, end=None, extra=None,
               known=None):
    """Writes the code at [start, end) of a section as assembly. extra maps
    run addresses to more names for labels; known maps run addresses to the
    names put in comments where an instruction uses the address."""
    end = sec.size if end is None else end
    data = sec.data[start:end]
    vaddr = sec.vaddr + start
    with tempfile.TemporaryDirectory() as work:
        items = nd.disassemble(tools, data, vaddr, work)
    syms = section_symbols(coff, sec, start, end)
    for addr, name in (extra or {}).items():
        if vaddr <= addr <= vaddr + len(data) and \
                name not in syms.get(addr - vaddr, []):
            syms[addr - vaddr].append(name)
    starts = {off for off, _, _ in items}

    def note(line):
        if not known or line.startswith((";", "}")):
            return line
        names = [known[int(a, 16)] for a in ADDRESS.findall(line)
                 if int(a, 16) in known]
        return line + "\t; " + ", ".join(names) if names else line
    lines = ["; %s%s: %d bytes at $%08x (loaded at $%08x)"
             % (sec.name, " +$%x" % start if start else "", len(data),
                vaddr, sec.paddr + start),
             "\t.section code", "\t.origin $%08x" % vaddr]

    def names_at(off):
        for name in syms.get(off, []):
            # Labels are global to the file: a name used twice (static
            # functions of different files) or not a valid label is kept as
            # a comment.
            if LABEL.match(name) and name not in used:
                used.add(name)
                lines.append("%s:" % name)
            else:
                lines.append("; %s" % name)

    for off, size, text in items:
        for inside in sorted(o for o in syms if off < o < off + size
                             and o not in starts):
            lines.append("; %s at +%d in the next packet"
                         % (", ".join(syms[inside]), inside - off))
        names_at(off)
        if text is None:
            lines.append("\t.dc.b " + ",".join(
                "$%02x" % b for b in data[off:off + size]))
        else:
            for t in text.split("\n"):
                lines.append(note(t if t.startswith(("{", "}", "\t"))
                                  else "\t" + t))
    names_at(len(data))
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")
    return len(items)


def auto_pieces(tools, sec):
    """The section cut into code and data pieces by nd.code_ranges."""
    with tempfile.TemporaryDirectory() as work:
        items = nd.disassemble(tools, sec.data, sec.vaddr, work)
    pieces = []
    at = 0
    for start, end in nd.code_ranges(items, sec.data) + [(sec.size,
                                                           sec.size)]:
        if start > at:
            pieces.append(dict(kind="data", offset=at, size=start - at,
                               file="%s-%06x.bin" % (sec.name, at)))
        if end > start:
            pieces.append(dict(kind="code", offset=start, size=end - start,
                               file="%s-%06x.s" % (sec.name, start)))
        at = end
    return pieces


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--tools", required=True,
                    help="nuon-llvm bin directory (llvm-mc, llvm-objdump)")
    ap.add_argument("--data-only", action="store_true")
    ap.add_argument("--code-ranges", action="store_true")
    ap.add_argument("--pieces")
    ap.add_argument("--symbols", action="append", default=[])
    ap.add_argument("program")
    ap.add_argument("outdir")
    args = ap.parse_args()
    tools = os.path.abspath(args.tools)
    with open(args.program, "rb") as f:
        coff = nd.Coff(args.program, f.read())
    os.makedirs(args.outdir, exist_ok=True)
    layout = []
    used = set()
    # Names for addresses: the program's own symbols, and --symbols files
    # ("address name", # starts a comment).
    extra = {}
    for path in args.symbols:
        with open(path) as f:
            for line in f:
                parts = line.split("#")[0].split()
                if len(parts) >= 2:
                    extra.setdefault(int(parts[0], 16), parts[1])
    known = dict(extra)
    for sym in coff.defined_symbols():
        sec = coff.sections[sym.secnum - 1]
        if sec.is_text or sec.data is not None:
            known.setdefault(sec.vaddr + sym.value, sym.name)
    given = {}
    if args.pieces:
        with open(args.pieces) as f:
            given = {e["name"]: e["pieces"] for e in json.load(f)
                     if e["kind"] == "pieces"}
    for sec in coff.sections:
        entry = dict(name=sec.name, vaddr=sec.vaddr, paddr=sec.paddr,
                     size=sec.size)
        pieces = given.get(sec.name)
        if sec.data is not None and pieces is None and args.code_ranges:
            pieces = auto_pieces(tools, sec)
        if sec.data is None:
            entry["kind"] = "nobits"
        elif pieces is not None:
            entry["kind"] = "pieces"
            entry["pieces"] = pieces
            for pc in pieces:
                path = os.path.join(args.outdir, pc["file"])
                if pc["kind"] == "code":
                    if not args.data_only:
                        write_code(tools, coff, sec, path, used, pc["offset"],
                                   pc["offset"] + pc["size"], extra, known)
                else:
                    with open(path, "wb") as f:
                        f.write(sec.data[pc["offset"]:
                                         pc["offset"] + pc["size"]])
            print("%-10s %8d bytes: %d code bytes in %d pieces" % (
                sec.name, sec.size, sum(pc["size"] for pc in pieces
                                        if pc["kind"] == "code"),
                sum(1 for pc in pieces if pc["kind"] == "code")))
        elif sec.is_text:
            entry["kind"] = "code"
            entry["file"] = sec.name + ".s"
            if not args.data_only:
                n = write_code(tools, coff, sec,
                               os.path.join(args.outdir, entry["file"]),
                               used, extra=extra, known=known)
                print("%-10s %8d bytes  %6d packets" % (sec.name, sec.size,
                                                       n))
        else:
            entry["kind"] = "data"
            entry["file"] = sec.name + ".bin"
            with open(os.path.join(args.outdir, entry["file"]), "wb") as f:
                f.write(sec.data)
        layout.append(entry)
    with open(os.path.join(args.outdir, "layout.json"), "w") as f:
        json.dump(layout, f, indent=1)


if __name__ == "__main__":
    main()
