#!/usr/bin/env python3
"""Random differential testing of a NUON compiler.

Generates random C programs (C89 with GNU extensions, as GCC 2.95 takes it)
whose behaviour C defines fully, so that the program built for the host is
the reference: integer arithmetic in unsigned 32 bits with casts to the
narrow and signed types, shifts by masked amounts, divisions by divisors
that cannot be zero, array indices masked to the array, loops with bounded
trip counts, if/else, switch, early exits, calls between functions, byte
and halfword fields of structures, 64-bit products. Each program is a
perf/ test (perf_setup and perf_run, see harness/perf.h); it is built for
the host and with the compiler under test at each level, run in nuance-cli,
and its checksums compared.

  nuon-fuzz.py [--count N] [--seed S] [--levels O0,O1,O2,O3,Os]
               [--compiler clang] [--keep DIR]

Failing programs are kept in DIR (perf-build/fuzz by default) with the
command lines to reproduce them. The exit status is 1 if any failed.
"""
import argparse
import concurrent.futures
import importlib.util
import os
import random
import shutil
import subprocess
import sys

PERF = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location(
    "nuonperf", os.path.join(PERF, "nuon-perf.py"))
nuonperf = importlib.util.module_from_spec(spec)
spec.loader.exec_module(nuonperf)


class Gen:
    """One random program."""

    NARROW = ["u8", "s8", "u16", "s16"]

    def __init__(self, seed):
        self.r = random.Random(seed)
        self.seed = seed
        self.nfuncs = self.r.randint(2, 6)
        self.scalars = [(self.r.choice(["u32", "s32"] + self.NARROW), "g%d" % i)
                        for i in range(self.r.randint(3, 8))]
        self.arrays = [(t, "a%s" % t) for t in ["u8", "s8", "u16", "s16", "u32"]]
        self.out = []
        self.depth = 0

    # -- expressions, all of type u32 ------------------------------------

    def const(self):
        k = self.r.random()
        if k < 0.4:
            return "%du" % self.r.randint(0, 40)
        if k < 0.6:
            return "0x%xu" % (1 << self.r.randint(0, 31))
        if k < 0.7:
            return "0x%xu" % ((1 << self.r.randint(1, 31)) - 1)
        return "0x%xu" % self.r.getrandbits(32)

    def leaf(self, scope):
        k = self.r.random()
        if k < 0.25:
            return self.const()
        if k < 0.55 and scope:
            return self.r.choice(scope)
        if k < 0.7:
            t, n = self.r.choice(self.scalars)
            return "(u32)%s" % n
        if k < 0.85:
            t, n = self.r.choice(self.arrays)
            return "(u32)%s[%s & 15]" % (n, self.small(scope))
        f = self.r.choice(["a", "b", "c", "d"])
        return "(u32)st[%s & 3].%s" % (self.small(scope), f)

    def small(self, scope):
        if scope and self.r.random() < 0.7:
            return self.r.choice(scope)
        return "%du" % self.r.randint(0, 15)

    def expr(self, scope, depth=0):
        if depth > 2 or self.r.random() < 0.3:
            return self.leaf(scope)
        e = lambda: self.expr(scope, depth + 1)
        k = self.r.randint(0, 30)
        if k <= 6:
            op = self.r.choice(["+", "-", "*", "&", "|", "^", "+"])
            return "(%s %s %s)" % (e(), op, e())
        if k == 7:
            return "(%s << (%s & 31))" % (e(), e())
        if k == 8:
            return "(%s >> (%s & 31))" % (e(), e())
        if k == 9:
            return "(u32)((s32)%s >> (%s & 31))" % (e(), e())
        if k == 10:
            return "(%s / (%s | 1u))" % (e(), e())
        if k == 11:
            return "(%s %% ((%s & 255u) + 1u))" % (e(), e())
        if k == 12:
            return "(u32)((s32)%s / (s32)((%s & 1023u) + 1u))" % (e(), e())
        if k == 13:
            c = self.r.choice([3, 5, 7, 10, 12, 100, 255, 1000, 65535])
            return self.r.choice(["(%s / %du)", "(%s %% %du)",
                                  "(u32)((s32)%s / %d)",
                                  "(u32)((s32)%s %% %d)"]) % (e(), c)
        if k == 14:
            cmp = self.r.choice(["<", "<=", ">", ">=", "==", "!="])
            if self.r.random() < 0.5:
                return "(u32)(%s %s %s)" % (e(), cmp, e())
            return "(u32)((s32)%s %s (s32)%s)" % (e(), cmp, e())
        if k == 15:
            return "(%s ? %s : %s)" % (e(), e(), e())
        if k == 16:
            t = self.r.choice(self.NARROW)
            return "(u32)(%s)%s" % (t, e())
        if k == 17:
            return "(~%s)" % e()
        if k == 18:
            return "(0u - %s)" % e()
        if k == 19:
            x = e()
            return "((s32)%s < 0 ? 0u - %s : %s)" % (x, x, x)
        if k == 20:
            x = e()
            return ("((s32)%s > 32767 ? 32767u : (s32)%s < -32768 ? "
                    "(u32)-32768 : %s)" % (x, x, x))
        if k == 21:
            a, b = e(), e()
            return "((s32)%s < (s32)%s ? %s : %s)" % (a, b, a, b)
        if k == 22:
            return "(u32)(((u64)%s * (u64)%s) >> 32)" % (e(), e())
        if k == 23:
            return "(u32)(((s64)(s32)%s * (s32)%s) >> %d)" % (
                e(), e(), self.r.randint(0, 40))
        if k == 24:
            x, n = e(), self.r.randint(1, 31)
            return "((%s << %d) | (%s >> %d))" % (x, n, x, 32 - n)
        if k == 25:
            return "(%s * %du)" % (e(), self.r.choice([2, 3, 5, 12, 31, 100]))
        if k == 26:
            return "(%s + (%s << %d))" % (e(), e(), self.r.randint(1, 15))
        if k in (27, 28):
            # 64-bit sums, differences and comparisons.
            a = "(((u64)%s << 32) | %s)" % (e(), e())
            b = "(((u64)%s << %d) + %s)" % (e(), self.r.randint(0, 32), e())
            if k == 27:
                return "(u32)((%s %s %s) >> %d)" % (
                    a, self.r.choice("+-"), b, self.r.choice([0, 16, 32, 40]))
            return "(u32)(%s %s %s)" % (
                a, self.r.choice(["<", "<=", ">", ">=", "==", "!="]), b)
        return "(%s && %s)" % (e(), e())

    # -- statements -----------------------------------------------------

    def lvalue(self, scope, locals_):
        k = self.r.random()
        if k < 0.35 and locals_:
            return self.r.choice(locals_)
        if k < 0.55:
            return self.r.choice(self.scalars)[1]
        if k < 0.8:
            t, n = self.r.choice(self.arrays)
            return "%s[%s & 15]" % (n, self.small(scope))
        return "st[%s & 3].%s" % (self.small(scope), self.r.choice("abcd"))

    def emit(self, line):
        self.out.append("  " * self.depth + line)

    def stmt(self, scope, locals_, depth):
        k = self.r.random()
        if self.callees and self.r.random() < 0.12:
            # A call changes globals, and C leaves unspecified whether the
            # rest of an expression reads them before or after the call: so
            # calls are statements of their own, their arguments free of
            # calls, and only a local takes part in a compound assignment.
            f = self.r.choice(self.callees)
            call = "%s(%s, %s)" % (f, self.expr(scope), self.expr(scope))
            if locals_ and self.r.random() < 0.5:
                op = self.r.choice(["=", "+=", "^=", "-=", "|="])
                self.emit("%s %s %s;" % (self.r.choice(locals_), op, call))
            else:
                self.emit("%s = %s;" % (self.lvalue(scope, locals_), call))
        elif depth > 1 or k < 0.5:
            lv = self.lvalue(scope, locals_)
            op = self.r.choice(["=", "=", "+=", "^=", "-=", "|="])
            self.emit("%s %s %s;" % (lv, op, self.expr(scope)))
        elif k < 0.6:
            self.emit("if (%s) {" % self.expr(scope))
            self.block(scope, locals_, depth + 1)
            if self.r.random() < 0.5:
                self.emit("} else {")
                self.block(scope, locals_, depth + 1)
            self.emit("}")
        elif k < 0.75:
            i = "i%d" % depth
            if self.r.random() < 0.5:
                bound = "%du" % self.r.randint(1, 12)
            else:
                bound = "(%s & 15u)" % self.expr(scope)
            self.emit("for (%s = 0; %s < %s; %s++) {" % (i, i, bound, i))
            self.block(scope + [i], locals_, depth + 1)
            if self.r.random() < 0.3:
                self.emit("  if (%s) break;" % self.expr(scope + [i]))
            self.emit("}")
        elif k < 0.85:
            n = "n%d" % depth
            self.emit("%s = 0;" % n)
            self.emit("while ((%s) && %s < %du) {" % (
                self.expr(scope), n, self.r.randint(1, 30)))
            self.block(scope + [n], locals_, depth + 1)
            self.emit("  %s++;" % n)
            self.emit("}")
        else:
            self.emit("switch (%s & 7u) {" % self.expr(scope))
            for c in self.r.sample(range(8), self.r.randint(2, 6)):
                self.emit("case %d:" % c)
                self.block(scope, locals_, depth + 1)
                if self.r.random() < 0.8:
                    self.emit("  break;")
            self.emit("default:")
            self.block(scope, locals_, depth + 1)
            self.emit("}")

    def block(self, scope, locals_, depth):
        self.depth += 1
        for _ in range(self.r.randint(1, 3)):
            self.stmt(scope, locals_, depth)
        self.depth -= 1

    def decls(self):
        self.emit("u32 i0, i1, i2, i3, n0, n1, n2, n3;")
        self.emit("u32 l0 = %s, l1 = %s, l2 = %s;" % (
            self.const(), self.const(), self.const()))

    # -- the program ----------------------------------------------------

    def program(self):
        o = self.out
        o.append("/* Generated by nuon-fuzz.py, seed %d. */" % self.seed)
        o.append('#include "perf.h"')
        o.append("/* PERF_EXPECT host */")
        for t, n in self.scalars:
            o.append("static %s %s;" % (t, n))
        for t, n in self.arrays:
            o.append("static %s %s[16];" % (t, n))
        o.append("static struct { u8 a; s16 b; u32 c; s8 d; } st[4];")
        self.callees = []
        for f in range(self.nfuncs):
            name = "f%d" % f
            o.append("static u32 %s(u32 p0, u32 p1)" % name)
            o.append("{")
            self.depth = 0
            self.decls()
            locals_ = ["l0", "l1", "l2"]
            scope = ["p0", "p1"] + locals_
            self.block(scope, locals_, 0)
            self.emit("  return %s;" % self.expr(scope))
            o.append("}")
            self.callees.append(name)
        o.append("void perf_setup(void)")
        o.append("{")
        o.append("  u32 i, x = %du;" % self.r.getrandbits(31))
        o.append("  for (i = 0; i < 16; i++) {")
        for t, n in self.arrays:
            o.append("    x = x * 1103515245u + 12345u;")
            o.append("    %s[i] = (%s)(x >> 7);" % (n, t))
        o.append("  }")
        o.append("  for (i = 0; i < 4; i++) {")
        o.append("    x = x * 1103515245u + 12345u;")
        o.append("    st[i].a = (u8)x; st[i].b = (s16)(x >> 8);")
        o.append("    st[i].c = x ^ 0x5a5a5a5au; st[i].d = (s8)(x >> 20);")
        o.append("  }")
        for t, n in self.scalars:
            o.append("  x = x * 1103515245u + 12345u;")
            o.append("  %s = (%s)(x >> 5);" % (n, t))
        o.append("}")
        o.append("u32 perf_run(void)")
        o.append("{")
        self.depth = 0
        self.decls()
        o.append("  u32 h = HASH0;")
        for _ in range(self.r.randint(2, 6)):
            f = self.r.choice(self.callees)
            o.append("  MIX(h, %s(%s, %s));" % (f, self.const(), self.const()))
        self.block(["l0", "l1", "l2"], ["l0", "l1", "l2"], 0)
        o.append("  for (i0 = 0; i0 < 16; i0++) {")
        for t, n in self.arrays:
            o.append("    MIX(h, %s[i0]);" % n)
        o.append("  }")
        o.append("  for (i0 = 0; i0 < 4; i0++) {")
        o.append("    MIX(h, st[i0].a); MIX(h, st[i0].b); MIX(h, st[i0].c);"
                 " MIX(h, st[i0].d);")
        o.append("  }")
        for t, n in self.scalars:
            o.append("  MIX(h, %s);" % n)
        o.append("  MIX(h, l0 + l1 + l2);")
        o.append("  return h;")
        o.append("}")
        return "\n".join(o) + "\n"


def host_checksum(src, work):
    exe = os.path.join(work, "host")
    cc = os.environ.get("CC", "cc")
    r = subprocess.run([cc, "-O0", "-w", "-DPERF_HOST",
                        "-I" + nuonperf.HARNESS,
                        os.path.join(nuonperf.HARNESS, "main.c"), src, "-o",
                        exe], capture_output=True, text=True)
    if r.returncode:
        return None, r.stderr
    try:
        r = subprocess.run([exe], capture_output=True, text=True, timeout=20)
    except subprocess.TimeoutExpired:
        return None, "host run timed out"
    return int(r.stdout.strip(), 16), None


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--count", type=int, default=50)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--levels", default="O0,O1,O2,O3,Os")
    ap.add_argument("--compiler", default="clang")
    ap.add_argument("--tools", default=os.path.join(nuonperf.ROOT, "build",
                                                    "bin"))
    ap.add_argument("--nuance-cli", default=shutil.which("nuance-cli"))
    ap.add_argument("--keep", default=os.path.join(nuonperf.ROOT, "perf-build",
                                                   "fuzz"))
    ap.add_argument("--sdk-toolchain", choices=["win32", "linux"],
                    default="linux")
    ap.add_argument("--clang-flags")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--timeout", type=int, default=120)
    ap.add_argument("--no-memcap", dest="memcap", action="store_false")
    args = ap.parse_args()
    if not args.nuance_cli:
        nuonperf.die("no nuance-cli: give --nuance-cli")
    args.nuance_cli = os.path.abspath(args.nuance_cli)
    work = os.path.abspath(args.keep)
    os.makedirs(work, exist_ok=True)
    levels = args.levels.split(",")
    tc = nuonperf.Toolchains(args)

    def one(seed):
        name = "fuzz%d" % seed
        d = os.path.join(work, name)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, name + ".c")
        with open(src, "w") as f:
            f.write(Gen(seed).program())
        expect, err = host_checksum(src, d)
        if expect is None:
            return seed, ["host: " + (err or "?")[:300]]
        bad = []
        for level in levels:
            cof, _, err = nuonperf.build_one(tc, d, name, args.compiler, level,
                                             source=src)
            if err:
                bad.append("-%s: %s" % (level, err.splitlines()[0][:200]))
                continue
            r = nuonperf.run_one(args, cof)
            if "error" in r:
                bad.append("-%s: %s" % (level, r["error"]))
            elif r["cold_checksum"] != expect or r["warm_checksum"] != expect:
                bad.append("-%s: %08x %08x, host %08x" % (
                    level, r["cold_checksum"], r["warm_checksum"], expect))
        if not bad:
            shutil.rmtree(d, ignore_errors=True)
        return seed, bad

    failed = 0
    try:
        with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
            for seed, bad in pool.map(one, range(args.seed,
                                                 args.seed + args.count)):
                if bad:
                    failed += 1
                    print("seed %d FAILED: %s (kept in %s)" % (
                        seed, "; ".join(bad), os.path.join(work,
                                                           "fuzz%d" % seed)))
                    sys.stdout.flush()
    finally:
        tc.close()
    print("%d of %d programs failed" % (failed, args.count))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
