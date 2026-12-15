#!/usr/bin/env python3
"""Compile the C and C++ tests in test/run with clang and run them in Nuance.

Each test prints its results with kprintf. The output must match the
.expected file next to the test, which holds what the program prints when
built with the VM Labs compiler (mgcc, or mg++ for C++). With --mgcc the
expected output is produced again from mgcc and mg++ builds and compared
too. Tests of the C++ standard library, which the VM Labs SDK does not have,
are built with clang only; their expected output is the program's on the
host.

The ABI test is built from two files, abi_callee.c and abi_caller.c. Both
are compiled by each compiler and linked in all four combinations, so calls
cross between code from the two compilers.

With --player, the tests run on a real NUON player instead, through the
debugger (debugger/host/nuondbg.py run, which needs a player at the debug
monitor with nuonstub 22): the programs are linked as ELF files for it.

usage: nuon-run-tests.py --tools DIR (--nuance-cli PATH | --player) [--mgcc]
                         [--keep DIR] [test ...]
"""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TESTS = os.path.join(ROOT, "test", "run")
# Tests the VM Labs compilers cannot build.
CLANG_ONLY = {"cxx_lib"}


def run(cmd, **kw):
    r = subprocess.run(cmd, capture_output=True, text=True, errors="replace",
                       **kw)
    if r.returncode:
        raise RuntimeError("%s failed:\n%s%s" % (cmd[0], r.stdout, r.stderr))
    return r


# nuance-cli's exit status when every MPE has halted, as a test program does
# when main returns.
EXIT_HALTED = 3


def nuance(cli, cof, out):
    """Runs a program until it halts and returns what it printed."""
    txt = out + ".txt"
    # Not captured: a broken program can make the emulator print without end.
    r = subprocess.run([cli, "--frames", "1200", "--no-video", "--kprintf",
                        txt, cof], stdin=subprocess.DEVNULL,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if r.returncode != EXIT_HALTED:
        raise RuntimeError("the program did not halt (nuance-cli exit status "
                           "%d)" % r.returncode)
    with open(txt, errors="replace") as f:
        return f.read()


NUONDBG = os.path.join(ROOT, "debugger", "host", "nuondbg.py")


def player(tools, cof, out):
    """Runs a program on the player until main returns and returns what it
    printed."""
    elf = out + ".elf"
    run([os.path.join(tools, "nuon-cof2elf"), cof, "-o", elf])
    txt, log = out + ".txt", out + ".log"
    env = dict(os.environ, PATH=tools + os.pathsep + os.environ.get("PATH", ""))
    # The link can drop a message now and then: try again once when the
    # stub stopped answering.
    for attempt in range(2):
        with open(txt, "wb") as f, open(log, "wb") as e:
            r = subprocess.run([sys.executable, NUONDBG, "run", elf, "--timeout", "120"],
                               stdin=subprocess.DEVNULL, stdout=f, stderr=e, env=env)
        with open(log, errors="replace") as e:
            if not r.returncode or "no answer from nuonstub" not in e.read():
                break
        time.sleep(5)
    if r.returncode:
        with open(log, errors="replace") as e:
            raise RuntimeError("the program did not finish on the player:\n" +
                               e.read())
    with open(txt, errors="replace") as f:
        return f.read()


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--tools", required=True, help="directory with clang")
    ap.add_argument("--nuance-cli")
    ap.add_argument("--player", action="store_true",
                    help="run on a NUON player through the debugger")
    ap.add_argument("--mgcc", action="store_true",
                    help="also build with mgcc ($VMLABS must be set)")
    ap.add_argument("--opt", default="-O2")
    ap.add_argument("--keep", help="keep the build files in this directory")
    ap.add_argument("tests", nargs="*")
    args = ap.parse_args()
    if not args.nuance_cli and not args.player:
        ap.error("give --nuance-cli or --player")

    clang = os.path.join(os.path.abspath(args.tools), "clang")
    work = args.keep or tempfile.mkdtemp(prefix="nuon-run-")
    os.makedirs(work, exist_ok=True)
    sources = {os.path.splitext(f)[0]: f for f in os.listdir(TESTS)
               if f.endswith((".c", ".cpp")) and not f.startswith("abi_")}
    names = args.tests or sorted(sources) + ["abi"]

    def cc(compiler, src, out, link=True):
        cxx = src[0].endswith(".cpp")
        if compiler == "clang":
            cmd = [clang + ("++" if cxx else ""), "--target=nuon", args.opt,
                   "-I", TESTS]
        else:
            cmd = ["mg++" if cxx else "mgcc", "-O2", "-I", TESTS]
        if not link:
            cmd.append("-c")
        run(cmd + src + ["-o", out])

    def link(objs, out):
        run([clang, "--target=nuon"] + objs + ["-o", out])

    compilers = ["clang", "mgcc"] if args.mgcc else ["clang"]
    failed = 0
    for name in names:
        with open(os.path.join(TESTS, name + ".expected")) as f:
            expected = f.read()
        builds = []
        if name == "abi":
            objs = {}
            for c in compilers:
                for part in ("callee", "caller"):
                    o = os.path.join(work, "abi_%s.%s.o" % (part, c))
                    cc(c, [os.path.join(TESTS, "abi_%s.c" % part)], o, False)
                    objs[part, c] = o
            for a in compilers:
                for b in compilers:
                    out = os.path.join(work, "abi.%s-%s.cof" % (a, b))
                    link([objs["callee", a], objs["caller", b]], out)
                    builds.append(("callee %s, caller %s" % (a, b), out))
        else:
            for c in compilers:
                if c != "clang" and name in CLANG_ONLY:
                    continue
                out = os.path.join(work, "%s.%s.cof" % (name, c))
                cc(c, [os.path.join(TESTS, sources[name])], out)
                builds.append((c, out))
        for what, cof in builds:
            try:
                if args.player:
                    got = player(os.path.abspath(args.tools), cof, cof)
                else:
                    got = nuance(args.nuance_cli, cof, cof)
            except RuntimeError as e:
                got = str(e)
            if got == expected:
                print("PASS %s (%s)" % (name, what))
                continue
            failed += 1
            print("FAIL %s (%s)" % (name, what))
            exp_lines, got_lines = expected.splitlines(), got.splitlines()
            for i in range(max(len(exp_lines), len(got_lines))):
                e = exp_lines[i] if i < len(exp_lines) else "<missing>"
                g = got_lines[i] if i < len(got_lines) else "<missing>"
                if e != g:
                    print("  line %d\n    expected: %s\n    got:      %s"
                          % (i + 1, e, g))
                    break
    if not args.keep:
        shutil.rmtree(work)
    print("%d failed" % failed)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
