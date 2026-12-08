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

nuon-relink.py assembles these back into the program. With --data-only,
only the data files and layout.json are written: what a project that keeps
its code as source needs from the original program at build time.

usage: nuon-split.py --tools DIR [--data-only] PROGRAM OUTDIR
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


def section_symbols(coff, sec):
    """{offset: [names]} of the program's symbols in a section."""
    out = collections.defaultdict(list)
    for s in coff.symbols:
        if s.secnum == sec.index and s.sclass in (nd.C_EXT, nd.C_STAT,
                                                   nd.C_LABEL):
            if s.name != sec.name and 0 <= s.value <= sec.size:
                out[s.value].append(s.name)
    return out


def write_code(tools, coff, sec, path, used):
    with tempfile.TemporaryDirectory() as work:
        items = nd.disassemble(tools, sec.data, sec.vaddr, work)
    syms = section_symbols(coff, sec)
    starts = {off for off, _, _ in items}
    lines = ["; %s: %d bytes at $%08x (loaded at $%08x)"
             % (sec.name, sec.size, sec.vaddr, sec.paddr),
             "\t.section code", "\t.origin $%08x" % sec.vaddr]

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
                "$%02x" % b for b in sec.data[off:off + size]))
        else:
            for t in text.split("\n"):
                lines.append(t if t.startswith(("{", "}", "\t"))
                             else "\t" + t)
    names_at(sec.size)
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")
    return len(items)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--tools", required=True,
                    help="nuon-llvm bin directory (llvm-mc, llvm-objdump)")
    ap.add_argument("--data-only", action="store_true")
    ap.add_argument("program")
    ap.add_argument("outdir")
    args = ap.parse_args()
    tools = os.path.abspath(args.tools)
    with open(args.program, "rb") as f:
        coff = nd.Coff(args.program, f.read())
    os.makedirs(args.outdir, exist_ok=True)
    layout = []
    used = set()
    for sec in coff.sections:
        entry = dict(name=sec.name, vaddr=sec.vaddr, paddr=sec.paddr,
                     size=sec.size)
        if sec.data is None:
            entry["kind"] = "nobits"
        elif sec.is_text:
            entry["kind"] = "code"
            entry["file"] = sec.name + ".s"
            if not args.data_only:
                n = write_code(tools, coff, sec,
                               os.path.join(args.outdir, entry["file"]),
                               used)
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
