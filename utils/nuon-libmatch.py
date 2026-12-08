#!/usr/bin/env python3
"""Rebuild the members of a NUON SDK library with the original SDK tools and
compare each with the original object.

Each library is described by a TOML file:

    archive = "lib/libmutil.a"          # in the reference SDK tree (or
                                        # "tools:lib/..." in the tools SDK)
    source = "sdk:lib/src/mutil"        # "sdk:" = in the reference tree,
                                        # "tools:" = in the tools SDK's
                                        # vmlabs, "upstream:" = in the
                                        # --upstream directory, otherwise
                                        # relative to this file; may be a
                                        # list of directories
    cflags = ["-Os", "-fomit-frame-pointer"]
    asflags = ["-fcoff", "-nologo", "-c", "-g"]
    include = ["sdk:include/nuon"]      # optional extra -I directories
    toolchain = "win32"                 # optional: "linux" or "win32"

    [dirs."sdk:lib/src/MML2D/src/mrplib"]   # optional settings for the
    cflags = ["-O3", "-mreopt"]             # sources under a directory

    [[groups]]                          # optional: members built from one
    source = "upstream:gcc-2.95.3/gcc/libgcc2.c"    # source, each with its
    members = ["_muldi3.o", "_divdi3.o"]            # own define ({stem} is
    define = "-DL{stem}"                            # the member's name
    cflags = ["-O2"]                                # without .o)

    [members."vidset.o"]                # optional per-member settings
    source = "vidset.c"                 # relative to the first source
                                        # directory, or with a prefix
    cflags = ["-O2"]
    include = ["../src/libiberty"]      # extra -I directories, first
    toolchain = "linux"
    note = "why it differs"

A member's source is the file in the source directories (searched
recursively) with the member's name and a .c, .cpp, .cc or .s extension, in
any case. When several directories have one, the first listed wins, so
source written for the project can replace an upstream file.

Every member gets one status:
    match   identical sections, relocations and symbols
    pad     identical except junk in a section's end padding, which llama
            writes as zeros (the original tools left whatever was in memory)
    diff    differs; the report lists which functions still match
    nosrc   no source for this member
    error   the source did not build

With --search, members whose source builds but doesn't match are rebuilt
with other flags: C with each combination of -O0..-O3/-Os,
-fomit-frame-pointer and -mreopt/-mreopt-more (keeping the -D, -I and -m
options), assembly with and without -c, -g and llama's -O1/-O2. The flags
that match are reported, for both toolchains.

The toolchain is the build of the SDK tools to use: "linux" (VM Labs' Linux
SDK, cc1 of March 2001) or "win32" (SDK release 2, cc1 of August 2001, run
with Wine). The default is --toolchain, itself "linux" by default.

With --keep DIR, each member that doesn't match is saved as
DIR/<library>/<member>.rebuilt.o and .orig.o. With --show MEMBER, only that
member is rebuilt and the difference between the two disassemblies is
printed (needs --tools, the nuon-llvm bin directory).

usage: nuon-libmatch.py --sdk SDK --ref REF [--upstream DIR] [--search]
                        [--json OUT]
                        [--markdown OUT] [--keep DIR]
                        [--show MEMBER --tools DIR] library.toml...

SDK is a nuon-sdk checkout with Linux tools (cubanismo/nuon-sdk); REF is the
reference SDK tree whose libraries and headers are matched (the vmlabs
directory of the original SDK2 install, with SDK/vmlabs/lib/specs copied into
its lib directory). DIR holds unpacked upstream sources (newlib-1.7.0,
gcc-2.95.3) that "upstream:" paths refer to.
"""
import argparse
import difflib
import itertools
import json
import os
import shutil
import subprocess
import sys
import tempfile
import tomllib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nuondecomp as nd  # noqa: E402

SOURCE_EXTS = (".c", ".cpp", ".cc", ".s")


def resolve(path, sdk, base):
    if path.startswith("sdk:"):
        return os.path.join(sdk.ref, path[4:])
    if path.startswith("tools:"):
        return os.path.join(sdk.tools_vmlabs, path[6:])
    if path.startswith("upstream:"):
        if not getattr(sdk, "upstream", None):
            raise SystemExit("%s needs --upstream" % path)
        return os.path.join(sdk.upstream, path[9:])
    return os.path.normpath(os.path.join(base, path))


def find_sources(root):
    """Maps lower-case stem -> [paths] for every source file under root."""
    found = {}
    for dirpath, _, files in os.walk(root):
        for f in files:
            stem, ext = os.path.splitext(f)
            if ext.lower() in SOURCE_EXTS:
                found.setdefault(stem.lower(), []).append(
                    os.path.join(dirpath, f))
    return found


def search_asflags(base):
    plain = [f for f in base if f not in ("-c", "-g", "-O1", "-O2")]
    for c, g, opt in itertools.product([[], ["-c"]], [[], ["-g"]],
                                       [[], ["-O1"], ["-O2"]]):
        yield plain + c + g + opt


def search_flags(base):
    keep = [f for f in base if f.startswith(("-D", "-I", "-U", "-m"))
            and not f.startswith("-mreopt")]
    for opt, fp, reopt in itertools.product(
            ["-O0", "-O1", "-O2", "-O3", "-Os"],
            [[], ["-fomit-frame-pointer"]],
            [[], ["-mreopt"], ["-mreopt-more"]]):
        yield keep + [opt] + fp + reopt


def build(sdk, src, out, cflags, asflags, incs, toolchain):
    # Build from the source's directory with its bare name, as the SDK
    # makefiles did: the name ends up in the object (__FILE__ in assert()).
    ext = os.path.splitext(src)[1]
    cwd, name = os.path.split(src)
    if ext.lower() == ".s":
        return sdk.assemble(name, out, asflags, cwd, toolchain)
    # gcc compiles .C (upper case) as C++.
    return sdk.compile_c(name, out, cflags + ["-I" + d for d in incs], cwd,
                         cxx=ext in (".cpp", ".cc", ".C"), toolchain=toolchain)


def match_library(sdk, cfg_path, search, tmp, keep=None, only=None,
                  toolchain="linux"):
    with open(cfg_path, "rb") as f:
        cfg = tomllib.load(f)
    base = os.path.dirname(os.path.abspath(cfg_path))
    archive = cfg["archive"]
    archive = resolve(archive if archive.startswith("tools:")
                      else "sdk:" + archive, sdk, base)
    roots = cfg.get("source", [])
    roots = [resolve(r, sdk, base)
             for r in ([roots] if isinstance(roots, str) else roots)]
    srcroot = roots[0] if roots else None
    sources = {}
    for r in roots:
        for stem, paths in find_sources(r).items():
            sources.setdefault(stem, paths)
    incs = [resolve(d, sdk, base) for d in cfg.get("include", [])]
    dirs = sorted(((resolve(d, sdk, base), v)
                   for d, v in cfg.get("dirs", {}).items()),
                  key=lambda dv: -len(dv[0]))
    overrides = cfg.get("members", {})
    grouped = {}
    for g in cfg.get("groups", []):
        for m in g["members"]:
            grouped[m] = g
    results = []
    with open(archive, "rb") as f:
        members = nd.read_archive(f.read())
    for name, data in members:
        if only and name != only:
            continue
        over = dict(grouped.get(name, {}))
        over.update(overrides.get(name, {}))
        res = dict(member=name, status=None, source=None, notes=[],
                   functions={}, flags=None, note=over.get("note"))
        results.append(res)
        orig = nd.Coff(name, data)
        stem = os.path.splitext(name)[0].lower()
        if "source" in over:
            cands = [resolve(over["source"], sdk, srcroot)]
        else:
            cands = sources.get(stem, [])
        if not cands:
            res["status"] = "nosrc"
            res["functions"] = {fn.name: False for fn in nd.functions(orig)}
            continue
        if len(cands) > 1:
            res["status"] = "error"
            res["notes"].append("several sources: %s" % ", ".join(
                os.path.relpath(c, srcroot) for c in cands))
            continue
        src = cands[0]
        res["source"] = src
        group = next((v for d, v in dirs
                      if src.startswith(d.rstrip("/") + "/")), {})
        cflags = over.get("cflags", group.get("cflags", cfg.get("cflags", [])))
        asflags = over.get("asflags",
                           group.get("asflags", cfg.get("asflags", [])))
        tc = over.get("toolchain", group.get("toolchain",
                                             cfg.get("toolchain", toolchain)))
        if "define" in over:
            cflags = cflags + [over["define"].format(
                stem=os.path.splitext(name)[0])]
        idirs = ([os.path.dirname(src)]
                 + [resolve(d, sdk, base) for d in over.get("include", [])]
                 + roots + incs)
        out = os.path.join(tmp, "rebuilt.o")
        if os.path.exists(out):
            os.unlink(out)
        rc, log = build(sdk, src, out, cflags, asflags, idirs, tc)
        if rc or not os.path.exists(out):
            res["status"] = "error"
            res["notes"].append(log.strip().splitlines()[-1:] and
                                log.strip().splitlines()[-1] or "failed")
            continue
        with open(out, "rb") as f:
            status, notes, funcs = nd.compare(nd.Coff(name, f.read()), orig)
        res.update(status=status, notes=notes, functions=funcs, toolchain=tc,
                   flags=cflags if not src.lower().endswith(".s") else asflags)
        if keep and status != nd.MATCH:
            d = os.path.join(keep, os.path.basename(archive))
            os.makedirs(d, exist_ok=True)
            stem = os.path.join(d, os.path.splitext(name)[0])
            shutil.copy(out, stem + ".rebuilt.o")
            with open(stem + ".orig.o", "wb") as f:
                f.write(data)
            res["kept"] = stem
        if search and status == nd.DIFF:
            hits = []
            is_asm = src.lower().endswith(".s")
            for stc, flags in itertools.product(
                    ["linux", "win32"],
                    list(search_asflags(asflags) if is_asm
                         else search_flags(cflags))):
                os.path.exists(out) and os.unlink(out)
                rc, _ = build(sdk, src, out, cflags if is_asm else flags,
                              flags if is_asm else asflags, idirs, stc)
                if rc or not os.path.exists(out):
                    continue
                with open(out, "rb") as f:
                    st, _, _ = nd.compare(nd.Coff(name, f.read()), orig)
                if st != nd.DIFF:
                    hits.append("%s: %s" % (stc, " ".join(flags)))
            res["search"] = hits
    return dict(library=os.path.basename(archive), config=cfg_path,
                members=results)


def summary(lib):
    counts = {}
    nf = mf = 0
    for m in lib["members"]:
        counts[m["status"]] = counts.get(m["status"], 0) + 1
        nf += len(m["functions"])
        mf += sum(m["functions"].values())
    return counts, nf, mf


def markdown(libs):
    lines = ["# Library rebuild status", "",
             "Written by nuon-libmatch.py. match: identical; pad: identical "
             "but for junk in alignment padding; diff: differs; nosrc: no "
             "source yet; error: the source didn't build.", "",
             "| Library | Members | match | pad | diff | nosrc | error "
             "| Functions matching |", "|---|---:|---:|---:|---:|---:|---:|---:|"]
    for lib in libs:
        c, nf, mf = summary(lib)
        lines.append("| %s | %d | %s | %d/%d |" % (
            lib["library"], len(lib["members"]),
            " | ".join(str(c.get(k, 0)) for k in
                       ("match", "pad", "diff", "nosrc", "error")), mf, nf))
    lines += ["", "Members marked match or nosrc aren't listed below."]
    for lib in libs:
        rows = [m for m in lib["members"]
                if m["status"] not in ("match", "nosrc")]
        if not rows:
            continue
        lines += ["", "## %s" % lib["library"], "",
                  "| Member | Status | Functions | Notes |",
                  "|---|---|---:|---|"]
        for m in rows:
            notes = "; ".join(m["notes"])
            if m.get("note"):
                notes = (notes + "; " if notes else "") + m["note"]
            if m.get("search"):
                notes += "; matches with `%s`" % "`, `".join(m["search"])
            elif "search" in m:
                notes += "; no flag combination matches"
            lines.append("| %s | %s | %d/%d | %s |" % (
                m["member"], m["status"], sum(m["functions"].values()),
                len(m["functions"]), notes.replace("|", "\\|")))
    return "\n".join(lines) + "\n"


def disassemble(tools, obj, tmp):
    elf = os.path.join(tmp, "show.elf")
    subprocess.run([os.path.join(tools, "nuon-cof2elf"), obj, "-o", elf],
                   check=True)
    out = subprocess.run([os.path.join(tools, "llvm-objdump"), "-d", "-r",
                          elf], capture_output=True, text=True,
                         check=True).stdout
    return out.splitlines(keepends=True)[2:]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--sdk", required=True)
    ap.add_argument("--ref", required=True)
    ap.add_argument("--upstream")
    ap.add_argument("--search", action="store_true")
    ap.add_argument("--json")
    ap.add_argument("--markdown")
    ap.add_argument("--keep")
    ap.add_argument("--show")
    ap.add_argument("--tools")
    ap.add_argument("--toolchain", choices=["linux", "win32"],
                    default="linux")
    ap.add_argument("configs", nargs="+")
    args = ap.parse_args()
    if args.show and not args.tools:
        ap.error("--show needs --tools")
    sdk = nd.Sdk(os.path.abspath(args.sdk), os.path.abspath(args.ref))
    sdk.upstream = args.upstream and os.path.abspath(args.upstream)
    libs = []
    with tempfile.TemporaryDirectory(prefix="libmatch-") as tmp:
        for cfg in args.configs:
            lib = match_library(sdk, cfg, args.search, tmp,
                                keep=args.keep or (args.show and tmp),
                                only=args.show, toolchain=args.toolchain)
            libs.append(lib)
            if args.show:
                for m in lib["members"]:
                    print("%s: %s %s" % (m["member"], m["status"],
                                         "; ".join(m["notes"])))
                    if m.get("kept"):
                        sys.stdout.writelines(difflib.unified_diff(
                            disassemble(args.tools, m["kept"] + ".orig.o",
                                        tmp),
                            disassemble(args.tools, m["kept"] + ".rebuilt.o",
                                        tmp),
                            "original", "rebuilt", lineterm="\n", n=2))
                continue
            c, nf, mf = summary(lib)
            print("%-14s %s  functions %d/%d" % (
                lib["library"], " ".join("%s %d" % kv for kv in
                                         sorted(c.items())), mf, nf))
    sdk.close()
    if args.json:
        with open(args.json, "w") as f:
            json.dump(libs, f, indent=1)
    if args.markdown:
        with open(args.markdown, "w") as f:
            f.write(markdown(libs))


if __name__ == "__main__":
    main()
