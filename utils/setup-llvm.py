#!/usr/bin/env python3
"""Prepare an LLVM source tree with the NUON target.

Downloads the LLVM release named in llvm-version.txt (once; it is cached),
checks its SHA-256, extracts the parts needed to build the tools and the
runtime libraries (LLVM, clang, lld, LLDB, compiler-rt's builtins, libunwind,
libc++abi and libc++), applies patches/llvm-nuon.patch and installs this
repository's NUON sources into the tree, by symbolic link (--link, for
development) or by copy.

usage: setup-llvm.py [--dest DIR] [--cache DIR] [--link]
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tarfile
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# Paths in this repository that are added to the LLVM tree.
OVERLAY = ["llvm/lib/Target/NUON", "llvm/tools/nuon-elf2cof",
           "llvm/tools/nuon-cof2elf", "llvm/tools/nuon-ld",
           "llvm/tools/nuon-createcd", "llvm/tools/nuon-coffpack",
           "llvm/tools/nuon-vmstrip", "llvm/tools/nuon-makeapp",
           "llvm/tools/nuon-blessdriver", "llvm/tools/nuon-blessdisk",
           "llvm/tools/nuon-hash-image", "llvm/tools/nuon-authinfo",
           "llvm/tools/nuon-h2i", "llvm/tools/nuon-datatool",
           "llvm/tools/nuon-gfx", "llvm/tools/nuon-midi",
           "lld/ELF/Arch/NUON.cpp", "lldb/source/Plugins/ABI/NUON",
           "clang/lib/Basic/Targets/NUON.h", "clang/lib/Basic/Targets/NUON.cpp",
           "clang/lib/CodeGen/Targets/NUON.cpp",
           "clang/lib/Driver/ToolChains/NUON.h",
           "clang/lib/Driver/ToolChains/NUON.cpp"]
# Parts of the release archive the build needs (LLVM, clang, lld and LLDB,
# and for the runtime libraries compiler-rt's builtins and the C++ runtimes).
# lld's and LLDB's builds also want their docs directories, and the
# runtimes' builds theirs.
KEEP = ("llvm/", "cmake/", "third-party/", "libc/", "lld/", "lldb/", "clang/",
        "compiler-rt/lib/builtins/", "compiler-rt/LICENSE.TXT",
        "libunwind/", "libcxxabi/", "libcxx/", "runtimes/")
SKIP = ("llvm/test/", "llvm/unittests/", "llvm/docs/", "llvm/benchmarks/",
        "llvm/examples/", "libc/test/", "libc/docs/", "libc/utils/",
        "libc/benchmarks/", "lld/test/", "lld/unittests/", "lldb/test/",
        "lldb/unittests/", "clang/test/",
        "clang/unittests/", "clang/docs/", "clang/www/", "libunwind/test/",
        "libcxxabi/test/", "libcxx/test/", "libcxx/benchmarks/")


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--dest", default=os.path.join(ROOT, "build", "llvm-project"),
                    help="where to put the LLVM source tree")
    ap.add_argument("--cache", default=os.path.join(ROOT, "build", "cache"),
                    help="where to keep the downloaded archive")
    ap.add_argument("--link", action="store_true",
                    help="link the NUON sources instead of copying them")
    args = ap.parse_args()

    version, digest = open(os.path.join(ROOT, "llvm-version.txt")).read().split()
    name = "llvm-project-%s.src.tar.xz" % version
    url = ("https://github.com/llvm/llvm-project/releases/download/"
           "llvmorg-%s/%s" % (version, name))
    os.makedirs(args.cache, exist_ok=True)
    archive = os.path.join(args.cache, name)
    if not os.path.exists(archive) or sha256(archive) != digest:
        print("downloading", url)
        tmp = archive + ".part"
        urllib.request.urlretrieve(url, tmp)
        os.replace(tmp, archive)
    if sha256(archive) != digest:
        sys.exit("checksum mismatch for " + archive)

    if os.path.exists(args.dest):
        shutil.rmtree(args.dest)
    os.makedirs(args.dest)
    prefix = "llvm-project-%s.src/" % version
    print("extracting into", args.dest)
    with tarfile.open(archive) as tar:
        members = []
        for m in tar:
            if not m.name.startswith(prefix):
                continue
            rel = m.name[len(prefix):]
            if not rel.startswith(KEEP) or rel.startswith(SKIP):
                continue
            m.name = rel
            members.append(m)
        tar.extractall(args.dest, members=members, filter="data")

    patch = os.path.join(ROOT, "patches", "llvm-nuon.patch")
    print("applying", patch)
    # Keep git from finding an enclosing repository (such as this one, when
    # the tree is under build/): inside one, "git apply" would skip the
    # patch's paths.
    env = dict(os.environ)
    env["GIT_CEILING_DIRECTORIES"] = os.path.dirname(os.path.abspath(args.dest))
    env.pop("GIT_DIR", None)
    subprocess.run(["git", "apply", "--whitespace=nowarn", "--verbose", patch],
                   cwd=args.dest, check=True, env=env)
    # Make sure it took.
    with open(os.path.join(args.dest, "llvm", "include", "llvm", "TargetParser",
                           "Triple.h")) as f:
        if "nuon," not in f.read():
            sys.exit("patches/llvm-nuon.patch was not applied")

    for rel in OVERLAY:
        src = os.path.join(ROOT, rel)
        dst = os.path.join(args.dest, rel)
        is_dir = os.path.isdir(src)
        if args.link:
            os.symlink(src, dst, target_is_directory=is_dir)
        elif is_dir:
            shutil.copytree(src, dst)
        else:
            shutil.copy2(src, dst)
        print("installed", rel)


if __name__ == "__main__":
    main()
