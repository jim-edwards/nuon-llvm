#!/usr/bin/env python3
"""Write the wiki's compatibility page from nuon-roundtrip.py results.

usage: compat-report.py --tools-version TEXT results.json [results.json...]
"""
import argparse
import collections
import json
import sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tools-version", required=True,
                    help="what was tested, e.g. a commit hash")
    ap.add_argument("--names", help="JSON map of file name to title")
    ap.add_argument("results", nargs="+")
    args = ap.parse_args()
    names = json.load(open(args.names)) if args.names else {}

    rows = []
    total = collections.Counter()
    shapes = collections.Counter()
    for path in args.results:
        for prog, r in json.load(open(path)).items():
            c = collections.Counter()
            mixed = False
            for s in r.get("sections", []):
                for k in ("bytes", "packets", "identical", "different", "unknown_bytes"):
                    c[k] += s[k]
                for k, v in s.get("markers", {}).items():
                    c["marker_" + k] += v
                c["sections"] += 1
                c["errors"] += 1 if s["error"] else 0
                mixed |= not s.get("code_section", True)
                for k, v in s["different_shapes"].items():
                    shapes[k] += v
            total += c
            rows.append((names.get(prog, prog), c, mixed))

    out = []
    w = out.append
    w("# Assembler compatibility")
    w("")
    w("How the NUON disassembler and assembler do on commercial NUON software.")
    w("Each program's code was disassembled with `llvm-objdump`, reassembled")
    w("with `llvm-mc -nuon-exact-encoding` at its original address, and compared")
    w("byte for byte with the original. The tool is `utils/nuon-roundtrip.py`.")
    w("")
    w("Tested: %s." % args.tools_version)
    w("")
    w("## Results")
    w("")
    w("| Program | Code bytes | Packets | Reassembled identically | Size markers | Not decoded (bytes) |")
    w("|---|---:|---:|---:|---:|---:|")
    for name, c, mixed in sorted(rows, key=lambda r: r[0].lower()):
        pct = 100.0 * c["identical"] / c["packets"] if c["packets"] else 0
        marks = c["marker_l"] + c["marker_x"] + c["marker_s"]
        note = " *" if mixed else ""
        w("| %s%s | %d | %d | %d (%.2f%%) | %d | %d |" % (
            name, note, c["bytes"], c["packets"], c["identical"], pct, marks,
            c["unknown_bytes"]))
    pct = 100.0 * total["identical"] / total["packets"] if total["packets"] else 0
    marks = total["marker_l"] + total["marker_x"] + total["marker_s"]
    w("| **All** | %d | %d | %d (%.2f%%) | %d | %d |" % (
        total["bytes"], total["packets"], total["identical"], pct, marks,
        total["unknown_bytes"]))
    w("")
    if any(m for _, _, m in rows):
        w("\\* Linked into a single section of code and data, so all of it was")
        w("disassembled; some of the packets are data that happens to decode.")
        w("")
    w("## What the columns mean")
    w("")
    w("- **Packets**: instruction packets the disassembler decoded.")
    w("- **Reassembled identically**: packets whose reassembled bytes equal the")
    w("  original.")
    w("- **Size markers**: instructions printed with `.l`, `.x` or `.s` because")
    w("  their encoding is longer than the assembler would pick for the same text.")
    w("  llama produced these when an operand was a symbol it could not see the")
    w("  value of, such as a `mv_s #label` or `jsr label` resolved by the")
    w("  linker. llama itself does not accept the markers. Without them these")
    w("  instructions would reassemble shorter.")
    w("- **Not decoded**: bytes in code sections that are not valid packets")
    w("  (data, mostly). They are reassembled as `.dc.b` and also come out")
    w("  identical.")
    w("")
    w("## Gaps")
    w("")
    if total["different"] == 0 and total["errors"] == 0:
        w("None found: every decoded packet reassembles to the original bytes.")
    else:
        w("Packets that did not reassemble identically, by instruction shape:")
        w("")
        for k, n in shapes.most_common():
            w("- `%s`: %d" % (k, n))
    w("")
    w("Gaps in the assembler's support for llama *source*, which these")
    w("results don't exercise, are listed in the")
    w("[design document](https://github.com/jim-edwards/nuon-llvm/blob/main/docs/design.md#llama-syntax).")
    print("\n".join(out))


if __name__ == "__main__":
    main()
