#!/usr/bin/env python3
"""Rebuild a NUON program from the sources nuon-split.py wrote, and compare.

Each code section is assembled from <section>.s (taken from the first
--src directory that has it, else from the split directory) with llvm-mc in
exact-encoding mode, and each data section is read from <section>.bin the
same way. The results replace the sections' contents in a copy of the
original program, which is written to OUT; the headers come from the
original. Every section is compared with the original and the first
difference reported. The exit status is 1 if anything differs.

usage: nuon-relink.py --tools DIR --orig PROGRAM --split DIR [--src DIR]...
                      -o OUT
"""
import argparse
import json
import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nuondecomp as nd  # noqa: E402


def find(name, dirs):
    for d in dirs:
        p = os.path.join(d, name)
        if os.path.exists(p):
            return p
    return None


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--tools", required=True)
    ap.add_argument("--orig", required=True)
    ap.add_argument("--split", required=True)
    ap.add_argument("--src", action="append", default=[])
    ap.add_argument("-o", dest="out", required=True)
    args = ap.parse_args()
    tools = os.path.abspath(args.tools)
    with open(args.orig, "rb") as f:
        orig = f.read()
    with open(os.path.join(args.split, "layout.json")) as f:
        layout = json.load(f)
    where = nd.section_file_offsets(orig)
    out = bytearray(orig)
    dirs = args.src + [args.split]
    bad = 0
    with tempfile.TemporaryDirectory() as work:
        for sec in layout:
            if sec["kind"] == "nobits":
                continue
            if sec["kind"] == "pieces":
                got, missing = b"", []
                for pc in sec["pieces"]:
                    path = find(pc["file"], dirs)
                    if path is None:
                        missing.append(pc["file"])
                    elif pc["kind"] == "code":
                        try:
                            got += nd.assemble_section(tools, path, work)
                        except RuntimeError as e:
                            print("%-10s %s" % (pc["file"],
                                                str(e).splitlines()[1:4]))
                            missing.append(pc["file"])
                    else:
                        with open(path, "rb") as f:
                            got += f.read()
                if missing:
                    print("%-10s missing or failed: %s"
                          % (sec["name"], ", ".join(missing)))
                    bad += 1
                    continue
                path = "pieces"
            else:
                path = find(sec["file"], dirs)
            if path is None:
                print("%-10s no %s in %s" % (sec["name"], sec["file"],
                                            ", ".join(dirs)))
                bad += 1
                continue
            try:
                if sec["kind"] == "pieces":
                    pass
                elif sec["kind"] == "code":
                    got = nd.assemble_section(tools, path, work)
                else:
                    with open(path, "rb") as f:
                        got = f.read()
            except RuntimeError as e:
                print("%-10s %s" % (sec["name"], str(e).splitlines()[1:4]))
                bad += 1
                continue
            off, size = where[sec["name"]]
            want = orig[off:off + size]
            if got == want:
                out[off:off + size] = got
                continue
            bad += 1
            n = min(len(got), size)
            first = next((i for i in range(n) if got[i] != want[i]), n)
            print("%-10s differs from %s: %d bytes, original %d; first "
                  "difference at $%08x" % (sec["name"], path, len(got), size,
                                           sec["vaddr"] + first))
            out[off:off + min(n, size)] = got[:min(n, size)]
    with open(args.out, "wb") as f:
        f.write(out)
    print("%s: %s" % (args.out, "identical" if not bad and out == orig
                      else "%d sections differ" % bad))
    sys.exit(1 if bad or out != orig else 0)


if __name__ == "__main__":
    main()
