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

With --symbols DIR, DIR/<program>.sym lists every library function found
("address name # library(member) build"): those found by their signature
and the others of their members, placed by their offsets in the object
(see place()), after the absolute symbols the libraries define (the BIOS
entry points in librombios).

usage: nuon-sigscan.py --libs LABEL=PATH [--libs ...] [--min-size N]
                       [--json OUT] [--markdown OUT] [--symbols DIR]
                       program...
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
        # (label, library, member) -> [(function, section, offset,
        # signature)]: where each function is in its object.
        self.layout = collections.defaultdict(list)
        # Absolute symbols the libraries define in the BIOS area (the entry
        # points in librombios): address -> (name, library, member).
        self.absolute = {}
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
                    for sym in obj.symbols:
                        # Only the BIOS area: other absolute symbols are
                        # constants or MPE-local addresses that mean
                        # different things in different libraries.
                        if sym.secnum == nd.N_ABS and \
                                sym.sclass == nd.C_EXT and \
                                0x80000000 <= sym.value < 0x80010000:
                            self.absolute.setdefault(sym.value,
                                                     (sym.name, lib, name))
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
                        self.layout[(label, lib, name)].append(
                            (fn.name, fn.section.name, fn.start, sig))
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


def function_starts(data, lo, hi):
    """Where functions start in data[lo:hi]: a frame being made (sub #16,r31,
    perhaps after ld_s rz,r29) right after a function's end (rts, its delay
    slots and padding)."""
    ends = (bytes.fromhex("061f8100"), bytes.fromhex("8100061f"),
            bytes.fromhex("f230061f"), bytes.fromhex("81008100"))
    out = []
    for p in range(max(lo, 4) & ~1, hi, 2):
        if data[p:p + 2] == b"\x16\x1f" and data[p - 2:p] == b"\xd1\x1d":
            continue
        if data[p:p + 2] in (b"\x16\x1f", b"\xd1\x1d") and \
                data[p - 4:p] in ends:
            out.append(p)
    return out


def place(hits, sigs):
    """{address: (function, library, member, build, exact)} of the library
    functions in a program.

    The linker keeps a member's functions together, so the functions found
    by their signatures place the rest of their member. A member is placed
    where two or more of its functions found agree, or one of at least 64
    bytes (a single small match can be chance). Each other function of the
    member whose code is where its offset says is named too, or whose code
    is found once elsewhere within the member's stretch (another version of
    the library moves functions). Functions whose code differs, between two
    that matched, are named in order when the function starts in between are
    as many and their sizes agree, marked as not exact."""
    anchors = collections.defaultdict(collections.Counter)
    biggest = collections.defaultdict(int)
    spans = collections.defaultdict(list)   # key -> [(section, start, end)]
    where = {}
    for sec, start, sig in hits:
        for label, lib, member, func in sig.owners:
            key = (label, lib, member)
            for name, sn, off, _ in sigs.layout[key]:
                if name == func:
                    anchors[key][(sec.index, sn, start - off)] += 1
                    spans[key].append((sec.index, start, start + sig.size))
                    biggest[(key, sec.index, sn, start - off)] = max(
                        biggest[(key, sec.index, sn, start - off)], sig.size)
                    where[sec.index] = sec
                    break
    exact, probable = {}, {}
    for key, bases in anchors.items():
        (si, secname, base), n = bases.most_common(1)[0]
        if n < 2 and biggest[(key, si, secname, base)] < 64:
            continue
        sec = where[si]
        entries = [e for e in sigs.layout[key] if e[1] == secname]
        ok = [e for e in entries if base + e[2] >= 0 and
              e[3].matches(sec.data, base + e[2])]
        for name, _, off, _ in ok:
            exact.setdefault(sec.vaddr + base + off, key + (name,))
        # A function of another version can be unchanged but moved: look for
        # it, once, within the member's stretch.
        if ok:
            # The stretch of every function of the member found, whatever
            # base it agrees with.
            lo = min(b for i, b, _ in spans[key] if i == si)
            hi = max(e for i, _, e in spans[key] if i == si)
            for name, _, off, sig in entries:
                if any(e[0] == name for e in ok) or sig.size < 8:
                    continue
                found = [a for a in range(lo & ~1, hi, 2)
                         if sig.matches(sec.data, a)]
                if len(found) == 1:
                    exact.setdefault(sec.vaddr + found[0], key + (name,))
                    ok.append((name, None, found[0] - base, sig))
        # Functions whose code differs: between two that matched, if there
        # are as many function starts as functions missing, and every size
        # agrees roughly, the missing ones are those, in order.
        order = {e[0]: k for k, e in enumerate(entries)}
        located = sorted((base + e[2], order[e[0]]) for e in ok
                         if e[0] in order)
        for (a1, k1), (a2, k2) in zip(located, located[1:]):
            if k2 <= k1 + 1:
                continue
            missing = entries[k1 + 1:k2]
            start = a1 + entries[k1][3].size
            found = [f for f in function_starts(sec.data, start - 8, a2)
                     if f >= start - 8]
            if len(found) != len(missing):
                continue
            sizes = [b2 - b1 for b1, b2 in zip(found, found[1:] + [a2])]
            if all(abs(sz - e[3].size) <= e[3].size // 4 + 8
                   for sz, e in zip(sizes, missing)):
                for f, e in zip(found, missing):
                    probable.setdefault(sec.vaddr + f, key + (e[0],))
    names = {}
    for addr, (label, lib, member, name) in probable.items():
        names[addr] = (name, lib, member, label, False)
    for addr, (label, lib, member, name) in exact.items():
        names[addr] = (name, lib, member, label, True)
    return names


def write_symbols(path, names, absolute):
    with open(path, "w") as f:
        f.write("# address  name  library(member) build, written by "
                "nuon-sigscan.py\n")
        for addr in sorted(absolute):
            name, lib, member = absolute[addr]
            f.write("%08x  %-32s # %s(%s) absolute\n" % (
                addr, name[1:] if name.startswith("_") else name, lib,
                member))
        for addr in sorted(names):
            name, lib, member, label, ok = names[addr]
            f.write("%08x  %-32s # %s(%s) %s%s\n" % (
                addr, name[1:] if name.startswith("_") else name, lib,
                member, label, "" if ok else ", code differs: placed by order and size"))


def analyse(program, sigs, symbols_dir=None):
    coff, code, hits, packed = scan(program, sigs.search)
    covered = sum(sig.size for _, _, sig in hits)
    placed = place(hits, sigs)
    if symbols_dir:
        os.makedirs(symbols_dir, exist_ok=True)
        write_symbols(os.path.join(symbols_dir, os.path.splitext(
            os.path.basename(program))[0] + ".sym"), placed, sigs.absolute)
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
                covered=covered, matches=len(hits), placed=len(placed),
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
    ap.add_argument("--symbols", metavar="DIR")
    ap.add_argument("programs", nargs="+")
    args = ap.parse_args()
    sigs = Signatures(args.libs, args.min_size)
    labels = [s.partition("=")[0] for s in args.libs]
    print("%d signatures from %d members" % (len(sigs.search),
                                             len(sigs.members)),
          file=sys.stderr)
    results = []
    for p in args.programs:
        r = analyse(p, sigs, args.symbols)
        results.append(r)
        print("%-50s code %7d KB  library %5.1f%%  functions %5d  "
              "placed %5d  named but different %d" % (
                  r["program"], r["code"] // 1024,
                  100.0 * r["covered"] / r["code"] if r["code"] else 0,
                  r["matches"], r["placed"],
                  sum(len(v) for v in r["differ"].values())))
    if args.json:
        with open(args.json, "w") as f:
            json.dump(results, f, indent=1)
    if args.markdown:
        with open(args.markdown, "w") as f:
            f.write(markdown(results, labels))


if __name__ == "__main__":
    main()
