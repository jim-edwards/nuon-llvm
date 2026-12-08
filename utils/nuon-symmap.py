#!/usr/bin/env python3
"""List the functions of a NUON program that kept its symbol table, by
source file, marking those that are SDK library code.

The COFF symbol table lists each source file (a .file entry) followed by
its symbols, among them where its code starts in each section. Every
function (a symbol in a code section) is listed under the file whose code
it is in with its address and size, and compared with the given SDK library
builds (as nuon-sigscan.py takes them): a function whose code matches a
library build's function of the same name is library code, the rest is the
program's own code to decompile.

usage: nuon-symmap.py --libs LABEL=PATH [--libs ...] [--json OUT]
                      [--markdown OUT] PROGRAM
"""
import argparse
import collections
import importlib.util
import json
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import nuondecomp as nd  # noqa: E402

C_FILE = 103


def load_sigscan():
    spec = importlib.util.spec_from_file_location(
        "sigscan", os.path.join(HERE, "nuon-sigscan.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def file_starts(data):
    """[(section number, run address, source file)]: where each source
    file's code starts in each section, from the section symbols (.text,
    .mprc...) that follow each .file entry in the symbol table."""
    _, img = nd.coff_image(data)
    _, _, _, symptr, nsyms, _, _ = struct.unpack(">HHIIIHH", img[:20])
    strtab = symptr + 18 * nsyms
    out = []
    current = None
    i = 0
    while i < nsyms:
        p = symptr + 18 * i
        if struct.unpack(">I", img[p:p + 4])[0] == 0:
            so = strtab + struct.unpack(">I", img[p + 4:p + 8])[0]
            name = img[so:img.index(b"\0", so)].decode("latin-1")
        else:
            name = img[p:p + 8].split(b"\0")[0].decode("latin-1")
        value, secnum = struct.unpack(">Ih", img[p + 8:p + 14])
        sclass, numaux = img[p + 16], img[p + 17]
        if sclass == C_FILE and numaux:
            aux = img[p + 18:p + 36]
            if aux[:4] == b"\0\0\0\0":
                so = strtab + struct.unpack(">I", aux[4:8])[0]
                current = img[so:img.index(b"\0", so)].decode("latin-1")
            else:
                current = aux.split(b"\0")[0].decode("latin-1")
        elif sclass == nd.C_STAT and secnum > 0 and name.startswith(".") \
                and current:
            out.append((secnum, value, current))
        i += 1 + numaux
    return sorted(out)


def file_at(starts, secnum, address):
    best = None
    for sn, start, name in starts:
        if sn == secnum and start <= address:
            best = name
    return best


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--libs", action="append", required=True)
    ap.add_argument("--json")
    ap.add_argument("--markdown")
    ap.add_argument("program")
    args = ap.parse_args()
    with open(args.program, "rb") as f:
        data = f.read()
    coff = nd.Coff(args.program, data)
    starts = file_starts(data)
    sigs = load_sigscan().Signatures(args.libs, 16)

    funcs = []
    for sec in coff.sections:
        if not sec.is_text or not sec.data:
            continue
        syms = sorted((s for s in coff.defined_symbols()
                       if s.secnum == sec.index), key=lambda s: s.value)
        for i, s in enumerate(syms):
            end = syms[i + 1].value if i + 1 < len(syms) else sec.size
            if end <= s.value:
                continue
            src = file_at(starts, s.secnum, sec.vaddr + s.value)
            libs = sorted({(o[1], o[0]) for o, sig in sigs.named.get(s.name, [])
                           if sig.matches(sec.data, s.value)})
            funcs.append(dict(name=s.name, file=src or "?", section=sec.name,
                              address=sec.vaddr + s.value, size=end - s.value,
                              library=libs[0][0] if libs else None,
                              builds=sorted({b for _, b in libs})))

    by_file = collections.OrderedDict()
    for fn in funcs:
        by_file.setdefault(fn["file"], []).append(fn)
    lib_bytes = sum(f["size"] for f in funcs if f["library"])
    own = [f for f in funcs if not f["library"]]
    print("%d functions in %d files: %d library (%d bytes), %d the "
          "program's own (%d bytes)" % (
              len(funcs), len(by_file), len(funcs) - len(own), lib_bytes,
              len(own), sum(f["size"] for f in own)))
    if args.json:
        with open(args.json, "w") as f:
            json.dump(funcs, f, indent=1)
    if args.markdown:
        lines = ["# Functions by source file", "",
                 "Written by nuon-symmap.py from the program's symbol table. "
                 "Library functions are those whose code matches an SDK "
                 "library build's function of the same name.", "",
                 "%d functions in %d source files: %d are SDK library code "
                 "(%d bytes), %d the program's own (%d bytes)." % (
                     len(funcs), len(by_file), len(funcs) - len(own),
                     lib_bytes, len(own), sum(f["size"] for f in own)), "",
                 "| Source file | Functions | Bytes | Library | Own |",
                 "|---|---:|---:|---:|---:|"]
        for name, fs in by_file.items():
            nl = sum(1 for f in fs if f["library"])
            lines.append("| %s | %d | %d | %d | %d |" % (
                name, len(fs), sum(f["size"] for f in fs), nl, len(fs) - nl))
        for name, fs in by_file.items():
            mine = [f for f in fs if not f["library"]]
            if not mine:
                continue
            lines += ["", "## %s" % name, "",
                      "| Function | Section | Address | Size |",
                      "|---|---|---|---:|"]
            for f in mine:
                lines.append("| `%s` | %s | $%08x | %d |" % (
                    f["name"].replace("|", "\\|"), f["section"],
                    f["address"], f["size"]))
        with open(args.markdown, "w") as f:
            f.write("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
