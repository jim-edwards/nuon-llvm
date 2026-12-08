#!/usr/bin/env python3
"""Build the compiler runtime library for NUON.

Compiles compiler-rt's builtins (integer, soft-float and conversion helpers)
with the NUON clang and archives them as libclang_rt.builtins.a in clang's
resource directory, where clang --target=nuon links it after the SDK
libraries. The SDK's libgcc comes first and provides most helpers; this
library fills in the ones it lacks, such as __floatunsidf and __unordsf2.

usage: build-runtime.py --tools DIR --src DIR [--out FILE]
"""
import argparse
import concurrent.futures
import os
import subprocess
import sys
import tempfile

# Builtins that do not apply: x87 and bfloat16 conversions, atomics, thread
# local storage emulation, startup and unwinding support.
SKIP = {
    "atomic", "atomic_flag_clear", "atomic_flag_clear_explicit",
    "atomic_flag_test_and_set", "atomic_flag_test_and_set_explicit",
    "atomic_signal_fence", "atomic_thread_fence", "crtbegin", "crtend",
    "divxc3", "emutls", "enable_execute_stack", "eprintf", "extendhfxf2",
    "fixunsxfdi", "fixunsxfsi", "fixunsxfti", "fixxfdi", "fixxfti",
    "floatdixf", "floattixf", "floatundixf", "floatuntixf", "mulxc3",
    "powixf2", "truncdfbf2", "truncsfbf2", "truncxfhf2", "truncxfbf2",
    "extendbfsf2", "gcc_personality_v0", "clear_cache", "os_version_check",
    "trampoline_setup", "cpu_model",
}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--tools", required=True,
                    help="directory with clang and llvm-ar")
    ap.add_argument("--src", required=True,
                    help="compiler-rt/lib/builtins of the LLVM source tree")
    ap.add_argument("--out", help="the archive to write (default: in clang's "
                    "resource directory)")
    args = ap.parse_args()

    exe = ".exe" if sys.platform == "win32" else ""
    clang = os.path.join(args.tools, "clang" + exe)
    ar = os.path.join(args.tools, "llvm-ar" + exe)
    out = args.out
    if not out:
        res = subprocess.run([clang, "--target=nuon", "-print-resource-dir"],
                             capture_output=True, text=True, check=True)
        out = os.path.join(res.stdout.strip(), "lib", "nuon",
                           "libclang_rt.builtins.a")
    os.makedirs(os.path.dirname(out), exist_ok=True)

    sources = sorted(f for f in os.listdir(args.src)
                     if f.endswith(".c") and f[:-2] not in SKIP)
    with tempfile.TemporaryDirectory() as tmp:
        def compile_one(f):
            obj = os.path.join(tmp, f[:-2] + ".o")
            r = subprocess.run([clang, "--target=nuon", "-O2", "-fno-builtin",
                                "-c", os.path.join(args.src, f), "-o", obj],
                               capture_output=True, text=True)
            return f, obj, r
        objs = []
        failed = False
        with concurrent.futures.ThreadPoolExecutor() as pool:
            for f, obj, r in pool.map(compile_one, sources):
                if r.returncode:
                    print("%s:\n%s" % (f, r.stderr), file=sys.stderr)
                    failed = True
                objs.append(obj)
        if failed:
            return 1
        if os.path.exists(out):
            os.remove(out)
        subprocess.run([ar, "rcs", out] + objs, check=True)
    print("wrote %s (%d objects)" % (out, len(objs)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
