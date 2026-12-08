#!/usr/bin/env python3
"""Find NUON SDK library functions in linked programs.

Every function of every object in the given library archives becomes a
signature: its bytes, with the fields its relocations fill in masked out.
Each code section of each program is searched for the signatures. A match
names the function and says which library build it came from, so the report
shows how much of a program is SDK library code and, from which builds
match, which SDK release it was linked with.

A member's functions are linked together, so a library build that matches
all functions of the members a program uses is strong evidence that the
program was linked with that build. A program packed by coffpack has
no code sections; all its loaded sections are searched. When the program
still has its symbol
table, functions whose names are found but whose code matches no build are
listed too: those come from a library version not given here.

Library builds are given as LABEL=DIR (every .a in DIR) or LABEL=FILE.a;
the same function in several builds with the same code matches all of them.

usage: nuon-sigscan.py --libs LABEL=PATH [--libs ...] [--min-size N]
                       [--json OUT] [--markdown OUT] program...
"""
import argparse
import collections
import glob
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nuondecomp as nd  # noqa: E402


# C++ functions g++ generates, whose code is the same for many classes:
# type-info functions and destructors.
GENERIC = re.compile(r"^(___tf|__\$_)")


class Signature:
    def __init__(self, body, mask):
        self.body = body
        self.mask = mask
        self.size = len(body)
        self.fixed = sum(1 for m in mask if m)
        # The longest run of unmasked bytes, to search for.
        best = (0, 0)
        start = None
        for i, m in enumerate(mask + b"\0"):
            if m and start is None:
                start = i
            elif not m and start is not None:
                if i - start > best[1] - best[0]:
                    best = (start, i)
                start = None
        self.anchor_off = best[0]
        self.anchor = body[best[0]:min(best[1], best[0] + 32)]
        self.owners = []    # (label, library, member, function)

    def matches(self, data, start):
        if start < 0 or start + self.size > len(data):
            return False
        seg = data[start:start + self.size]
        return all((s & m) == b for s, m, b in zip(seg, self.mask, self.body))


class Signatures:
    """Signatures of every function of the given library builds."""

    def __init__(self, specs, min_size):
        all_sigs = {}
        # (label, library, member) -> names of its functions that have a
        # searchable signature.
        self.members = collections.defaultdict(set)
        # Function name -> [(owner, signature)], however small.
        self.named = collections.defaultdict(list)
        seen = set()
        for spec in specs:
            label, _, path = spec.partition("=")
            paths = (sorted(glob.glob(os.path.join(path, "*.a")))
                     if os.path.isdir(path) else [path])
            for ar in paths:
                lib = os.path.basename(ar)
                with open(ar, "rb") as f:
                    contents = f.read()
                # Skip copies, such as libg.a, which is libc.a.
                if contents in seen:
                    continue
                seen.add(contents)
                try:
                    archive = nd.read_archive(contents)
                except ValueError as e:
                    print("%s: %s, skipped" % (ar, e), file=sys.stderr)
                    continue
                for name, data in archive:
                    try:
                        obj = nd.Coff(name, data)
                    except ValueError:
                        continue
                    for fn in nd.functions(obj):
                        body, mask = nd.masked(fn.body(), fn.relocs(),
                                               fn.start)
                        if not any(mask):
                            continue
                        sig = all_sigs.get((body, mask))
                        if sig is None:
                            sig = all_sigs[(body, mask)] = Signature(body,
                                                                     mask)
                        owner = (label, lib, name, fn.name)
                        sig.owners.append(owner)
                        self.named[fn.name].append((owner, sig))
        # Small functions match too much by chance to be searched for, and
        # code shared by differently named functions (C++ type-info
        # functions, trivial destructors) can't name the function it is.
        self.search = [sig for sig in all_sigs.values()
                       if sig.size >= min_size and sig.fixed >= min_size // 2
                       and len({o[3] for o in sig.owners}) == 1
                       and not GENERIC.match(sig.owners[0][3])]
        for sig in self.search:
            for label, lib, member, func in sig.owners:
                self.members[(label, lib, member)].add(func)


def scan(program, sigs):
    with open(program, "rb") as f:
        coff = nd.Coff(program, f.read())
    hits = []   # (section, offset, sig)
    code = 0
    # coffpack merges a program into one data section ("sysram"); with no
    # code section, search everything that is loaded.
    packed = not any(s.is_text and s.data for s in coff.sections)
    for sec in coff.sections:
        if not sec.data or not (sec.is_text or packed):
            continue
        code += sec.size
        data = sec.data
        for sig in sigs:
            pos = data.find(sig.anchor)
            while pos >= 0:
                start = pos - sig.anchor_off
                if start % 2 == 0 and sig.matches(data, start):
                    hits.append((sec, start, sig))
                pos = data.find(sig.anchor, pos + 1)
    # A library function is linked at most once: a signature found more
    # than once is too generic to tell anything.
    count = collections.Counter(id(sig) for _, _, sig in hits)
    hits = [h for h in hits if count[id(h[2])] == 1]
    # Longest first; drop matches inside bytes already claimed.
    hits.sort(key=lambda h: -h[2].size)
    claimed = collections.defaultdict(bytearray)
    kept = []
    for sec, start, sig in hits:
        c = claimed[sec.index]
        if len(c) < sec.size:
            c.extend(b"\0" * (sec.size - len(c)))
        if any(c[start:start + sig.size]):
            continue
        c[start:start + sig.size] = b"\1" * sig.size
        kept.append((sec, start, sig))
    return coff, code, kept, packed


def analyse(program, sigs):
    coff, code, hits, packed = scan(program, sigs.search)
    covered = sum(sig.size for _, _, sig in hits)
    # Per build: the functions found, by member. A member is complete when
    # all its functions that have a signature were found.
    found = collections.defaultdict(set)
    for _, _, sig in hits:
        for label, lib, member, func in sig.owners:
            found[(label, lib, member)].add(func)
    builds = collections.defaultdict(lambda: dict(members=0, complete=0,
                                                  functions=0))
    for key, funcs in found.items():
        b = builds[key[:2]]
        b["members"] += 1
        b["functions"] += len(funcs)
        if funcs >= sigs.members[key]:
            b["complete"] += 1
    # Library functions named in the program's symbol table: compare the
    # code at the symbol with each build's version of the function.
    named = collections.defaultdict(lambda: collections.Counter())
    differ = collections.defaultdict(list)
    for s in coff.defined_symbols():
        if s.sclass != nd.C_EXT or s.name not in sigs.named:
            continue
        sec = coff.sections[s.secnum - 1]
        if not sec.is_text or not sec.data:
            continue
        cands = sigs.named[s.name]
        lib = cands[0][0][1]
        labels = sorted({o[0] for o, sig in cands
                         if sig.matches(sec.data, s.value)})
        if labels:
            named[lib]["+".join(labels)] += 1
        else:
            named[lib]["differs"] += 1
            differ[lib].append(s.name)
    return dict(program=os.path.basename(program), code=code, packed=packed,
                covered=covered, matches=len(hits),
                symbols=len(coff.defined_symbols()),
                builds={"%s:%s" % k: v for k, v in sorted(builds.items())},
                named={k: dict(v) for k, v in sorted(named.items())},
                differ={k: sorted(v) for k, v in sorted(differ.items())})


def markdown(results, labels):
    lines = ["# SDK library code in programs", "",
             "Written by nuon-sigscan.py. Code is the size of the programs' "
             "code sections (of everything loaded, for a program packed by "
             "coffpack); library code is the part matching an SDK library "
             "function. Library builds: %s." % ", ".join(labels), "",
             "| Program | Code | Library code | Functions found | Symbols |",
             "|---|---:|---:|---:|---:|"]
    for r in results:
        lines.append("| %s | %d KB%s | %.1f%% | %d | %s |" % (
            r["program"], r["code"] // 1024,
            " (packed: whole image)" if r["packed"] else "",
            100.0 * r["covered"] / r["code"] if r["code"] else 0,
            r["matches"], r["symbols"] or "stripped"))
    for r in results:
        lines += ["", "## %s" % r["program"], ""]
        libs = sorted({k.split(":", 1)[1] for k in r["builds"]})
        if not libs:
            lines.append("No SDK library functions found.")
            continue
        lines += ["Members used, and for each build the members whose "
                  "functions all match:", "",
                  "| Library | " + " | ".join(labels) + " |",
                  "|---|" + "---:|" * len(labels)]
        for lib in libs:
            row = []
            for label in labels:
                b = r["builds"].get("%s:%s" % (label, lib))
                row.append("%d/%d" % (b["complete"], b["members"])
                           if b else "-")
            lines.append("| %s | %s |" % (lib, " | ".join(row)))
        if r["named"]:
            lines += ["", "Library functions named in the symbol table, by "
                      "the builds whose code is at the symbol:", "",
                      "| Library | Builds matching | Differs |",
                      "|---|---|---|"]
            for lib, counts in r["named"].items():
                same = ", ".join("%s %d" % kv for kv in sorted(counts.items())
                                 if kv[0] != "differs")
                diff = r["differ"].get(lib, [])
                shown = ", ".join("`%s`" % n for n in diff[:12])
                if len(diff) > 12:
                    shown += " and %d more" % (len(diff) - 12)
                lines.append("| %s | %s | %s |" % (
                    lib, same or "-",
                    "%d: %s" % (len(diff), shown) if diff else "-"))
    return "\n".join(lines) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--libs", action="append", required=True)
    ap.add_argument("--min-size", type=int, default=16)
    ap.add_argument("--json")
    ap.add_argument("--markdown")
    ap.add_argument("programs", nargs="+")
    args = ap.parse_args()
    sigs = Signatures(args.libs, args.min_size)
    labels = [s.partition("=")[0] for s in args.libs]
    print("%d signatures from %d members" % (len(sigs.search),
                                             len(sigs.members)),
          file=sys.stderr)
    results = []
    for p in args.programs:
        r = analyse(p, sigs)
        results.append(r)
        print("%-50s code %7d KB  library %5.1f%%  functions %5d  "
              "named but different %d" % (
                  r["program"], r["code"] // 1024,
                  100.0 * r["covered"] / r["code"] if r["code"] else 0,
                  r["matches"], sum(len(v) for v in r["differ"].values())))
    if args.json:
        with open(args.json, "w") as f:
            json.dump(results, f, indent=1)
    if args.markdown:
        with open(args.markdown, "w") as f:
            f.write(markdown(results, labels))


if __name__ == "__main__":
    main()
