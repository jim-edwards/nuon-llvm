#!/usr/bin/env python3
"""Build the runtime libraries for NUON.

Installs the C headers of runtime/c next to the tools (in
../include/nuon/c), where clang --target=nuon looks first: stdbool.h, whose
bool is the SDK's 4-byte enum, as mgcc has it.

Builds, with the NUON clang:

* compiler-rt's builtins (integer, soft-float and conversion helpers), as
  libclang_rt.builtins.a in clang's resource directory, where clang
  --target=nuon links it after the SDK libraries. The SDK's libgcc comes
  first and provides most helpers; this library fills in the ones it lacks,
  such as __floatunsidf and __unordsf2.
* libieeefp.a, next to the tools (in ../lib/nuon): compiler-rt's float and
  double addition, subtraction, multiplication, division and narrowing. The
  SDK's versions in libgcc truncate where IEEE 754 rounds to nearest; these
  round, but take two to three times as long. -lieeefp comes before libgcc
  on the command line, so it replaces them.
* libsdkfix.a, next to the tools (in ../lib/nuon): our own versions of
  libgcc members that fail on real hardware (runtime/sdkfix), with the same
  results. clang --target=nuon links it before the SDK libraries.

With the VM Labs SDK's headers (--sdk, or $VMLABS), also the C++ runtime,
next to the tools (in ../lib/nuon and ../include):

* libc99.a and its headers (runtime/c99), the parts of C99 that the SDK's C
  library lacks and libc++ needs;
* libunwind, libc++abi and libc++, built from the LLVM tree.

usage: build-runtime.py --tools DIR --llvm-src DIR [--sdk DIR] [--jobs N]
"""
import argparse
import concurrent.futures
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# Headers that take the place of clang's own for NUON C.
C_HEADERS = os.path.join(ROOT, "runtime", "c", "include")
# Builtins of our own, replacements for libgcc members, and the C99
# additions to the SDK's C library.
OWN_BUILTINS = os.path.join(ROOT, "runtime", "builtins")
SDK_FIX = os.path.join(ROOT, "runtime", "sdkfix")
C99 = os.path.join(ROOT, "runtime", "c99")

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
    # The SDK's libgcc has the comparisons these define besides the unordered
    # ones, which runtime/builtins provides on its own.
    "comparesf2", "comparedf2",
}

# The C++ runtime's configuration: no threads, clocks, files, locales or
# wide characters, which the SDK's C library does not have.
CXX_OPTIONS = [
    "-DLLVM_ENABLE_RUNTIMES=libunwind;libcxxabi;libcxx",
    "-DLLVM_DEFAULT_TARGET_TRIPLE=nuon",
    "-DLLVM_ENABLE_PER_TARGET_RUNTIME_DIR=ON",
    "-DLLVM_INCLUDE_TESTS=OFF",
    "-DLIBUNWIND_ENABLE_SHARED=OFF",
    "-DLIBUNWIND_ENABLE_THREADS=OFF",
    "-DLIBUNWIND_IS_BAREMETAL=ON",
    "-DLIBUNWIND_INCLUDE_TESTS=OFF",
    "-DLIBUNWIND_ENABLE_CROSS_UNWINDING=OFF",
    "-DLIBCXXABI_ENABLE_SHARED=OFF",
    "-DLIBCXXABI_ENABLE_THREADS=OFF",
    "-DLIBCXXABI_BAREMETAL=ON",
    "-DLIBCXXABI_USE_LLVM_UNWINDER=ON",
    "-DLIBCXXABI_ENABLE_EXCEPTIONS=ON",
    "-DLIBCXXABI_INCLUDE_TESTS=OFF",
    "-DLIBCXXABI_NON_DEMANGLING_TERMINATE=ON",
    "-DLIBCXX_ENABLE_SHARED=OFF",
    "-DLIBCXX_ENABLE_THREADS=OFF",
    "-DLIBCXX_ENABLE_MONOTONIC_CLOCK=OFF",
    "-DLIBCXX_ENABLE_RANDOM_DEVICE=OFF",
    "-DLIBCXX_ENABLE_FILESYSTEM=OFF",
    "-DLIBCXX_ENABLE_LOCALIZATION=OFF",
    "-DLIBCXX_ENABLE_WIDE_CHARACTERS=OFF",
    "-DLIBCXX_ENABLE_TIME_ZONE_DATABASE=OFF",
    "-DLIBCXX_ENABLE_EXCEPTIONS=ON",
    "-DLIBCXX_ENABLE_RTTI=ON",
    "-DLIBCXX_CXX_ABI=libcxxabi",
    "-DLIBCXX_ENABLE_STATIC_ABI_LIBRARY=OFF",
    "-DLIBCXX_ENABLE_VENDOR_AVAILABILITY_ANNOTATIONS=OFF",
    "-DLIBCXX_INCLUDE_TESTS=OFF",
    "-DLIBCXX_INCLUDE_BENCHMARKS=OFF",
]


def compile_all(jobs, sources, cmd):
    """Compiles each source with cmd + ["-c", source, "-o", object] into a
    temporary directory and returns it and the objects, or exits."""
    tmp = tempfile.mkdtemp()

    def one(src):
        obj = os.path.join(tmp, os.path.basename(src).rsplit(".", 1)[0] + ".o")
        r = subprocess.run(cmd + ["-c", src, "-o", obj], capture_output=True,
                           text=True)
        return src, obj, r

    objs, failed = [], False
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        for src, obj, r in pool.map(one, sources):
            if r.returncode:
                print("%s:\n%s" % (src, r.stderr), file=sys.stderr)
                failed = True
            objs.append(obj)
    if failed:
        shutil.rmtree(tmp)
        sys.exit(1)
    return tmp, objs


def archive(ar, out, objs):
    os.makedirs(os.path.dirname(out), exist_ok=True)
    if os.path.exists(out):
        os.remove(out)
    subprocess.run([ar, "rcs", out] + objs, check=True)
    print("wrote %s (%d objects)" % (out, len(objs)), flush=True)


# The correctly rounded replacements for libgcc's soft-float arithmetic.
IEEE_FP = ["addsf3", "subsf3", "mulsf3", "divsf3", "adddf3", "subdf3",
           "muldf3", "divdf3", "truncdfsf2"]


def install_c_headers(prefix):
    dest = os.path.join(prefix, "include", "nuon", "c")
    if os.path.exists(dest):
        shutil.rmtree(dest)
    shutil.copytree(C_HEADERS, dest)
    print("installed the C headers in", dest, flush=True)


def build_builtins(args, clang, ar, prefix):
    res = subprocess.run([clang, "--target=nuon", "-print-resource-dir"],
                         capture_output=True, text=True, check=True)
    out = os.path.join(res.stdout.strip(), "lib", "nuon",
                       "libclang_rt.builtins.a")
    src = os.path.join(args.llvm_src, "compiler-rt", "lib", "builtins")
    sources = sorted(os.path.join(src, f) for f in os.listdir(src)
                     if f.endswith(".c") and f[:-2] not in SKIP)
    sources += sorted(os.path.join(OWN_BUILTINS, f)
                      for f in os.listdir(OWN_BUILTINS) if f.endswith(".c"))
    tmp, objs = compile_all(args.jobs, sources,
                            [clang, "--target=nuon", "-O2", "-fno-builtin"])
    archive(ar, out, objs)
    archive(ar, os.path.join(prefix, "lib", "nuon", "libieeefp.a"),
            [os.path.join(tmp, f + ".o") for f in IEEE_FP])
    shutil.rmtree(tmp)


def build_sdkfix(args, clang, ar, prefix):
    sources = sorted(os.path.join(SDK_FIX, f) for f in os.listdir(SDK_FIX)
                     if f.endswith(".c"))
    tmp, objs = compile_all(args.jobs, sources,
                            [clang, "--target=nuon", "-O2", "-fno-builtin"])
    archive(ar, os.path.join(prefix, "lib", "nuon", "libsdkfix.a"), objs)
    shutil.rmtree(tmp)


def build_c99(args, clang, ar, prefix):
    inc = os.path.join(C99, "include")
    src = os.path.join(C99, "src")
    sources = sorted(os.path.join(src, f) for f in os.listdir(src)
                     if f.endswith(".c"))
    tmp, objs = compile_all(args.jobs, sources,
                            [clang, "--target=nuon", "--sysroot=" + args.sdk,
                             "-O2", "-isystem", inc])
    archive(ar, os.path.join(prefix, "lib", "nuon", "libc99.a"), objs)
    shutil.rmtree(tmp)
    dest = os.path.join(prefix, "include", "nuon", "c99")
    if os.path.exists(dest):
        shutil.rmtree(dest)
    shutil.copytree(inc, dest)
    print("installed the C99 headers in", dest, flush=True)


def build_cxx(args, tools, prefix):
    exe = ".exe" if sys.platform == "win32" else ""
    flags = "-isystem " + os.path.join(C99, "include").replace("\\", "/")
    build = os.path.join(prefix, "runtimes-build")
    cmd = ["cmake", "-G", "Ninja", "-S",
           os.path.join(args.llvm_src, "runtimes"), "-B", build,
           "-DCMAKE_BUILD_TYPE=MinSizeRel",
           "-DCMAKE_SYSTEM_NAME=Generic",
           "-DCMAKE_SYSTEM_PROCESSOR=nuon",
           "-DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY",
           "-DCMAKE_INSTALL_PREFIX=" + prefix,
           "-DCMAKE_SYSROOT=" + args.sdk,
           "-DCMAKE_C_FLAGS=" + flags,
           "-DCMAKE_CXX_FLAGS=" + flags]
    for lang, tool in (("C", "clang"), ("CXX", "clang++"), ("ASM", "clang")):
        cmd += ["-DCMAKE_%s_COMPILER=%s" % (lang,
                                            os.path.join(tools, tool + exe)),
                "-DCMAKE_%s_COMPILER_TARGET=nuon" % lang]
    cmd += ["-DCMAKE_AR=" + os.path.join(tools, "llvm-ar" + exe),
            "-DCMAKE_RANLIB=" + os.path.join(tools, "llvm-ranlib" + exe)]
    subprocess.run(cmd + CXX_OPTIONS, check=True)
    subprocess.run(["cmake", "--build", build, "-j", str(args.jobs),
                    "--target", "install-unwind", "install-cxxabi",
                    "install-cxx"], check=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--tools", required=True,
                    help="directory with clang, clang++, llvm-ar and "
                    "llvm-ranlib")
    ap.add_argument("--llvm-src", required=True,
                    help="the LLVM source tree (llvm-project)")
    ap.add_argument("--sdk", default=os.environ.get("VMLABS"),
                    help="the VM Labs SDK, for its headers (default: $VMLABS)")
    ap.add_argument("--jobs", type=int, default=8)
    args = ap.parse_args()

    tools = os.path.abspath(args.tools)
    exe = ".exe" if sys.platform == "win32" else ""
    clang = os.path.join(tools, "clang" + exe)
    ar = os.path.join(tools, "llvm-ar" + exe)
    prefix = os.path.dirname(tools)

    if args.sdk:
        args.sdk = os.path.abspath(args.sdk)
        if not os.path.exists(os.path.join(args.sdk, "include", "stdio.h")):
            sys.exit("no SDK headers in " + os.path.join(args.sdk, "include"))
    install_c_headers(prefix)
    build_builtins(args, clang, ar, prefix)
    build_sdkfix(args, clang, ar, prefix)
    if not args.sdk:
        print("no SDK given: not building the C++ runtime")
        return 0
    build_c99(args, clang, ar, prefix)
    build_cxx(args, tools, prefix)
    return 0


if __name__ == "__main__":
    sys.exit(main())
