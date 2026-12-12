#!/usr/bin/env python3
"""Build, run and report the NUON compiler performance tests.

Each test in perf/tests is a C file with a perf_setup and a timed perf_run
(see harness/perf.h). This script builds every test with each compiler at
each optimisation level, runs the programs in Nuance's headless runner
with its cycle model, checks the checksums the runs return, and collects
code sizes and cycle counts.

  nuon-perf.py run [--compilers sdk,clang] [--levels O0,O1,O2,O3,Os]
                   [--tests a,b] [--games-src DIR [--games doom]]
                   [--out DIR] [--json FILE] [--save]
      Builds and runs; writes the results (default perf-build/results.json)
      and prints a summary. --save also keeps them in perf/results.
      --games-src adds the games (perf/games), built from their source
      archives in DIR.
  nuon-perf.py report RESULTS.json [--wiki DIR] [--history DIR]
      Prints the comparison and, with --wiki, writes the wiki page
      Performance.md and its charts (images/perf/*.svg) into DIR.
  nuon-perf.py compare OLD.json NEW.json [--compiler clang]
      Shows how one compiler's numbers changed between two runs.
  nuon-perf.py profile TEST [--compiler clang] [--level O2]
      Builds and runs one test (or game) with a profile, and prints the
      cycles, packets and cache stalls of each function (all of the run).
  nuon-perf.py expect [--tests a,b]
      Computes each test's checksum on the host (cc -DPERF_HOST) and writes
      it into the test's PERF_EXPECT line.

The compilers:

  sdk         the VM Labs compiler of the SDK, mgcc (GCC 2.95.3), with
              -mreopt, which has the assembler (llama -O) pack instructions
              into packets: what the SDK's sample makefiles use
  sdk-plain   mgcc without -mreopt
  sdk-reopt2  mgcc with -mreopt -mreopt-more (llama -O2)
  clang       nuon-llvm's clang
  clang-local clang -mlocal, for code that runs from an MPE's local memory
              (no cache line placement): its size counts, not its speed

The SDK tools are those of SDK release 2 (cc1 of 13 August 2001, llama of
20 September 2001), the last that VM Labs published; they are Windows
programs and run with Wine. --sdk-toolchain linux uses the older Linux
builds in the same SDK instead, without Wine.

Needs $VMLABS (the SDK's vmlabs directory), --tools (nuon-llvm's bin
directory) and --nuance-cli (a Nuance headless runner with --perf).
"""
import argparse
import concurrent.futures
import datetime
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

PERF = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(PERF)
TESTS = os.path.join(PERF, "tests")
HARNESS = os.path.join(PERF, "harness")

COMPILERS = {
    "sdk": {"kind": "sdk", "flags": ["-mreopt"],
            "label": "SDK mgcc -mreopt"},
    "sdk-plain": {"kind": "sdk", "flags": [], "label": "SDK mgcc"},
    "sdk-reopt2": {"kind": "sdk", "flags": ["-mreopt", "-mreopt-more"],
                   "label": "SDK mgcc -mreopt-more"},
    "clang": {"kind": "clang", "flags": [], "label": "nuon-llvm clang"},
    # Code for an MPE's local memory: compared for size only, since the
    # tests run from the cache.
    "clang-local": {"kind": "clang", "flags": ["-mlocal"],
                    "label": "nuon-llvm clang -mlocal", "size_only": True},
}
LEVELS = ["O0", "O1", "O2", "O3", "Os"]

# The counters of the cycle model, per timed run.
COUNTERS = ["cycles", "packets", "instructions", "dead_cycles", "icache_stall",
            "dcache_stall", "isr_cycles", "icache_misses", "dcache_misses"]


def die(msg):
    sys.exit("nuon-perf: " + msg)


def test_names():
    return sorted(f[:-2] for f in os.listdir(TESTS) if f.endswith(".c"))


def expected_of(test):
    """The checksum a test's PERF_EXPECT line gives: an int, "sdk" (the
    SDK's -O0 build is the reference) or None (not set yet)."""
    text = open(os.path.join(TESTS, test + ".c")).read()
    m = re.search(r"PERF_EXPECT\s+(\w+)", text)
    if not m or m.group(1) == "0":
        return None
    if m.group(1) == "sdk":
        return "sdk"
    return int(m.group(1), 16)


# ---------------------------------------------------------------------------
# Object files
# ---------------------------------------------------------------------------

def coff_sections(data):
    """(name, size, kind) of each section of a NUON COFF file, kind one of
    code, data, bss."""
    _, nscns, _, _, _, opthdr, _ = struct.unpack(">HHIIIHH", data[:20])
    out = []
    off = 20 + opthdr
    for _ in range(nscns):
        name, _, _, size, _, _, _, _, _, flags = struct.unpack(
            ">8sIIIIIIIII", data[off:off + 44])
        name = name.split(b"\0")[0].decode("latin-1")
        kind = ("code" if flags & 0x20 else "bss" if flags & 0x80
                else "data")
        out.append((name, size, kind))
        off += 44
    return out


def coff_symbols(data):
    """{name: value} of a NUON COFF executable's symbols."""
    _, _, _, symptr, nsyms, _, _ = struct.unpack(">HHIIIHH", data[:20])
    strtab = symptr + 18 * nsyms
    syms = {}
    i = 0
    while i < nsyms:
        p = symptr + 18 * i
        if struct.unpack(">I", data[p:p + 4])[0] == 0:
            so = strtab + struct.unpack(">I", data[p + 4:p + 8])[0]
            name = data[so:data.index(b"\0", so)].decode("latin-1")
        else:
            name = data[p:p + 8].split(b"\0")[0].decode("latin-1")
        value, = struct.unpack(">I", data[p + 8:p + 12])
        syms.setdefault(name, value)
        i += 1 + data[p + 17]
    return syms


def elf_sections(data):
    """(name, size, kind) of each allocated section of a big-endian ELF32
    object."""
    shoff, = struct.unpack(">I", data[32:36])
    shentsize, shnum, shstrndx = struct.unpack(">HHH", data[46:52])
    secs = [struct.unpack(">IIIIIIIIII", data[shoff + i * shentsize:
                                             shoff + i * shentsize + 40])
            for i in range(shnum)]
    stroff = secs[shstrndx][4]
    out = []
    for name, stype, flags, _, _, size, _, _, _, _ in secs:
        if not flags & 2:  # SHF_ALLOC
            continue
        sname = data[stroff + name:data.index(b"\0", stroff + name)].decode()
        kind = ("code" if flags & 4 else "bss" if stype == 8 else "data")
        out.append((sname, size, kind))
    return out


def object_size(path):
    data = open(path, "rb").read()
    secs = elf_sections(data) if data[:4] == b"\x7fELF" else coff_sections(data)
    size = {"code": 0, "data": 0, "bss": 0}
    for _, n, kind in secs:
        size[kind] += n
    size["sections"] = {name: n for name, n, _ in secs if n}
    return size


# ---------------------------------------------------------------------------
# Compilers
# ---------------------------------------------------------------------------

def win_path(path):
    return "Z:" + os.path.abspath(path).replace("/", "\\")


class Toolchains:
    def __init__(self, args):
        self.vmlabs = os.path.abspath(os.environ.get("VMLABS", ""))
        if not os.path.isdir(os.path.join(self.vmlabs, "lib")):
            die("set $VMLABS to the SDK's vmlabs directory")
        self.tools = os.path.abspath(args.tools)
        self.clang = os.path.join(self.tools, "clang")
        self.sdk_toolchain = args.sdk_toolchain
        self.clang_flags = (args.clang_flags or "").split()
        self.linux_bin = os.path.join(self.vmlabs, "bin", "linux")
        self.win_bin = os.path.join(self.vmlabs, "bin", "win32")
        self.specs = None
        if self.sdk_toolchain == "win32":
            if not shutil.which("wine"):
                die("the SDK's Windows tools need Wine "
                    "(or use --sdk-toolchain linux)")
            fd, self.specs = tempfile.mkstemp(suffix=".specs")
            with os.fdopen(fd, "w") as f:
                f.write("*vmlabsdir:\n%s\n\n" %
                        win_path(self.vmlabs).replace("\\", "/"))
                f.write(open(os.path.join(self.vmlabs, "lib", "specs")).read())
            # A server that outlives each tool keeps every run fast.
            subprocess.run(["wineserver", "-p600"], env=self.wine_env(),
                           stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL, timeout=60)

    def close(self):
        if self.specs:
            os.unlink(self.specs)

    def wine_env(self):
        env = dict(os.environ)
        env["VMLABS"] = win_path(self.vmlabs)
        env["WINEPATH"] = win_path(self.win_bin)
        env["WINEDEBUG"] = "-all"
        # No crash dialog or debugger waiting for someone to answer.
        env["WINEDLLOVERRIDES"] = ("mscoree,mshtml=;winemenubuilder.exe=d;"
                                   "winedbg.exe=d")
        env.pop("DISPLAY", None)
        env.pop("WAYLAND_DISPLAY", None)
        return env

    def linux_env(self):
        env = dict(os.environ)
        env["VMLABS"] = self.vmlabs
        env["PATH"] = self.linux_bin + os.pathsep + env["PATH"]
        return env

    def compile(self, compiler, level, src, obj, flags=(), includes=()):
        """Compiles src to obj; flags and include directories come after
        the compiler's own options."""
        c = COMPILERS[compiler]
        flags = ["-" + level] + c["flags"] + list(flags)
        includes = [HARNESS] + list(includes)
        if c["kind"] == "clang":
            cmd = [self.clang, "--target=nuon"] + flags + self.clang_flags + [
                "-I" + i for i in includes] + ["-c", src, "-o", obj]
            env = dict(os.environ, VMLABS=self.vmlabs)
        elif self.sdk_toolchain == "win32":
            cmd = ["wine", os.path.join(self.win_bin, "mgcc-real.exe"),
                   "-specs=" + win_path(self.specs)] + flags + [
                "-I" + win_path(i) for i in includes] + [
                "-c", win_path(src), "-o", win_path(obj)]
            env = self.wine_env()
        else:
            cmd = [os.path.join(self.linux_bin, "mgcc")] + flags + [
                "-I" + i for i in includes] + ["-c", src, "-o", obj]
            env = self.linux_env()
        # Wine itself now and then crashes on start; try such a run again.
        r = None
        for attempt in range(3):
            try:
                r = subprocess.run(cmd, env=env, capture_output=True, text=True,
                                   errors="replace", stdin=subprocess.DEVNULL,
                                   timeout=120)
            except subprocess.TimeoutExpired:
                r = None
                continue
            if r.returncode == 0 or "wine: Unhandled" not in r.stderr:
                break
        if r is None:
            return "compile timed out: " + " ".join(cmd)
        if r.returncode or not os.path.exists(obj):
            return "compile failed: %s\n%s%s" % (" ".join(cmd), r.stdout,
                                                 r.stderr)
        return None

    def link(self, compiler, objs, out, sections=None, libs=()):
        """Links objs and libs; sections ({name: address}) places
        sections."""
        place = []
        for name, addr in (sections or {}).items():
            place += ["-Xlinker", "-T", "-Xlinker", "%s=0x%x" % (name, addr)]
        if COMPILERS[compiler]["kind"] == "clang":
            cmd = [self.clang, "--target=nuon", "-o", out] + objs + place + list(libs)
            env = dict(os.environ, VMLABS=self.vmlabs)
        else:
            cmd = [os.path.join(self.linux_bin, "mgcc"), "-o", out] + objs + place + list(libs)
            env = self.linux_env()
        r = subprocess.run(cmd, env=env, capture_output=True, text=True,
                           errors="replace", stdin=subprocess.DEVNULL)
        if r.returncode or not os.path.exists(out):
            return "link failed: %s\n%s%s" % (" ".join(cmd), r.stdout,
                                              r.stderr)
        return None


# A test's data, at the same addresses whatever the size of its code: the
# data cache's hits and misses then depend on the test and the compiler's
# code for it, not on where the code before the data happens to end. The
# sections start at different places in the cache's sets.
DATA_SECTIONS = {"data": 0x80040000, "rodata": 0x80044100,
                 ".rodata": 0x80046180, "bss": 0x80048200,
                 "comm": 0x80070300, "heap": 0x80078400}


def build_one(tc, out_dir, test, compiler, level, source=None):
    """Builds one program (perf/tests/TEST.c, or source); returns (cof
    path, size of the test's object, error)."""
    d = os.path.join(out_dir, compiler, level, test)
    os.makedirs(d, exist_ok=True)
    objs = []
    for src in (os.path.join(HARNESS, "main.c"),
                os.path.join(HARNESS, "marks.c"),
                source or os.path.join(TESTS, test + ".c")):
        obj = os.path.join(d, os.path.basename(src)[:-2] + ".o")
        if os.path.exists(obj):
            os.unlink(obj)
        err = tc.compile(compiler, level, src, obj)
        if err:
            return None, None, err
        objs.append(obj)
    if COMPILERS[compiler].get("size_only"):
        return None, object_size(objs[-1]), None
    cof = os.path.join(d, test + ".cof")
    err = tc.link(compiler, objs, cof, sections=DATA_SECTIONS)
    if err:
        return None, None, err
    return cof, object_size(objs[-1]), None


# ---------------------------------------------------------------------------
# Games
# ---------------------------------------------------------------------------

GAMES_DIR = os.path.join(PERF, "games")

# Games whose source is in the NUON homebrew collection, built from the
# archives as distributed (--games-src is the directory that holds them)
# with a harness of ours in perf/games/NAME, which replaces the game's
# platform code and times a fixed workload with the marks of main.c.
GAMES = {
    "doom": {
        "title": "Doom",
        "about": "VM Labs' port of Doom (shareware doom1.wad) playing demo1 "
                 "with -timedemo: start-up, then 199 frames",
        "archives": {"Doom - Source Code.zip": "doom/",
                     "Doom.zip": ""},
        # The port's makefile's objects, without its platform code
        # (i_main.c, i_system.c, merl_video.c, merl_sound.c, fileio.c,
        # cache.c) and helper MPE code (blit.s).
        "sources": """
            wi_stuff s_sound doomdef doomstat dstrings i_net tables f_finale
            f_wipe d_main d_net d_items g_game m_menu m_misc m_argv m_bbox
            m_fixed m_swap m_cheat m_random am_map p_ceilng p_doors p_enemy
            p_floor p_inter p_lights p_map p_maputl p_plats p_pspr p_setup
            p_sight p_spec p_switch p_mobj p_telept p_tick p_saveg p_user
            r_bsp r_data r_draw r_main r_plane r_segs r_sky r_things w_wad
            v_video st_lib st_stuff hu_stuff hu_lib z_zone info sounds
            """.split(),
        "harness": ["doomperf.c", "swap.c"],
        "flags": ["-DNORMALUNIX", "-D_OLD_JOYSTICK", "-DMERLIN",
                  "-D__BIG_ENDIAN__", "-DLOADFROMDISK"],
        # The source is 1990s C: implicit int and declarations, and
        # mismatched pointers.
        "clang_flags": ["-std=gnu89", "-w",
                        "-Wno-error=int-conversion",
                        "-Wno-error=incompatible-pointer-types",
                        "-Wno-error=implicit-function-declaration",
                        "-Wno-error=implicit-int"],
        # doom1.wad goes where the port's CD loader put it.
        "data": {"wad": ("doom1.wad", 0x40300000, "doom_wad")},
        "libs": ["-lmutil", "-lm"],
        "layouts": 32,
        # Checksums of the drawing requests after the first frame and
        # after the last: those of the SDK's -O0 build.
        "expect": (0xdffcddd0, 0x98b91a8d),
    },
}


# Games compared for size only: their time goes to waiting for the display
# and to the SDK's libraries, which both builds share. Source archives from
# the homebrew collection, or the SDK's own samples ("sdk": a directory of
# $VMLABS). The flags are their makefiles' apart from -O and -g.
SIZE_GAMES = {
    "bomb": ("BOMB", {"archives": {"BOMB - Source Code with Audio.zip": ""}},
             "bomb wave tga2 grafix sound"),
    "breakout": ("Breakout", {"archives": {"Breakout - Source Code.zip":
                                           "breakout/"}},
                 "breakout wave"),
    "chomp14e": ("Chomp 14E", {"archives": {"Chomp 14E - Source Code.zip": ""}},
                 "chomp wave"),
    "snake": ("Snake", {"archives": {"Snake - Source Code.zip": ""}},
              "test2 wave"),
    "samegame": ("SameGame (SDK sample)", {"sdk": "sample/Games/SameGame"},
                 "sg tga2 animate delete_group demo determine_group game "
                 "gamestats hilight initialize mycopy mycopy2 togglecolour "
                 "pause parser playagain score sound titlescreen auxvid2"),
    "chomp": ("Chomp (SDK sample)", {"sdk": "sample/Games/Chomp"},
              "chomp wave"),
}
for _name, (_title, _src, _sources) in SIZE_GAMES.items():
    GAMES[_name] = dict(_src, title=_title, size_only=True,
                        about="%s: code size only" % _title,
                        sources=_sources.split(), harness=[],
                        clang_flags=GAMES["doom"]["clang_flags"])


def game_names():
    return sorted(GAMES)


def prepare_game(tc, games_src, out_dir, name):
    """Extracts a game's archives into OUT/games/NAME/src (once) and
    assembles its data objects; returns (source dir, {data object: (ELF,
    COFF)}) or raises."""
    import zipfile
    g = GAMES[name]
    d = os.path.join(out_dir, "games", name)
    src = os.path.join(d, "src")
    stamp = os.path.join(src, ".extracted")
    if "sdk" in g:
        # An SDK sample: copied, since the SDK's path may hold spaces.
        if not os.path.exists(stamp):
            shutil.copytree(os.path.join(tc.vmlabs, g["sdk"]), src,
                            dirs_exist_ok=True)
            open(stamp, "w").close()
        return src, {}
    if not os.path.exists(stamp):
        os.makedirs(src, exist_ok=True)
        for archive, prefix in g["archives"].items():
            path = os.path.join(games_src, archive)
            if not os.path.exists(path):
                raise RuntimeError("no %s in %s" % (archive, games_src))
            with zipfile.ZipFile(path) as z:
                for info in z.infolist():
                    if info.is_dir() or not info.filename.startswith(prefix):
                        continue
                    rel = info.filename[len(prefix):]
                    if not rel or ".." in rel.split("/"):
                        continue
                    target = os.path.join(src, rel)
                    os.makedirs(os.path.dirname(target), exist_ok=True)
                    with z.open(info) as f, open(target, "wb") as o:
                        shutil.copyfileobj(f, o)
        open(stamp, "w").close()
    data = {}
    for section, (fname, _, sym) in g.get("data", {}).items():
        asm = os.path.join(d, section + ".s")
        elf = os.path.join(d, section + ".o")
        cof = os.path.join(d, section + ".cof.o")
        if not os.path.exists(cof):
            with open(asm, "w") as f:
                f.write("\t.section %s\n\t.export _%s\n\t.export _%s_end\n"
                        "_%s:\n\t.incbin \"%s\"\n_%s_end:\n" % (
                            section, sym, sym, sym, os.path.join(src, fname),
                            sym))
            subprocess.run([os.path.join(tc.tools, "llvm-mc"), "--triple=nuon",
                            "-filetype=obj", asm, "-o", elf], check=True)
            subprocess.run([os.path.join(tc.tools, "nuon-elf2cof"), elf,
                            "-o", cof], check=True)
        data[section] = (elf, cof)
    return src, data


def build_game(tc, out_dir, name, compiler, level, prepared, layouts=None):
    """Builds one game; returns (cof paths, size of the game's objects,
    error). The game is linked in the makefile's order and then in
    other orders (shuffled, the same ones every time), "layouts" in all:
    with a 4 KB direct-mapped instruction cache, where each function
    lands changes the time by as much as a tenth, and the mean over
    several layouts is fairer to both compilers than any one of them."""
    g = GAMES[name]
    src, data = prepared
    kind = COMPILERS[compiler]["kind"]
    flags = g.get("flags", []) + (g.get("clang_flags", []) if kind == "clang"
                                  else g.get("sdk_flags", []))
    d = os.path.join(out_dir, compiler, level, "game-" + name)
    os.makedirs(d, exist_ok=True)
    units = [(os.path.join(src, s + ".c"), True) for s in g["sources"]]
    units += [(os.path.join(GAMES_DIR, name, h), False) for h in g["harness"]]
    if not g.get("size_only"):
        units.append((os.path.join(HARNESS, "marks.c"), False))
    objs = []
    size = {"code": 0, "data": 0, "bss": 0}
    for path, counts in units:
        obj = os.path.join(d, os.path.basename(path)[:-2] + ".o")
        if os.path.exists(obj):
            os.unlink(obj)
        err = tc.compile(compiler, level, path, obj, flags, [src])
        if err:
            return None, None, err
        objs.append(obj)
        if counts:
            for k, v in object_size(obj).items():
                if k != "sections":
                    size[k] += v
    if COMPILERS[compiler].get("size_only"):
        return None, size, None
    import random
    data_objs = [data[sec][0 if kind == "clang" else 1] for sec in data]
    cofs = []
    if g.get("size_only"):
        return None, size, None
    for layout in range(layouts or g.get("layouts", 1)):
        order = list(objs)
        if layout:
            random.Random(layout).shuffle(order)
        cof = os.path.join(d, "%s-%d.cof" % (name, layout))
        err = tc.link(compiler, order + data_objs, cof,
                      {sec: addr for sec, (_, addr, _)
                       in g.get("data", {}).items()},
                      g.get("libs", []))
        if err:
            return None, None, err
        cofs.append(cof)
    return cofs, size, None


# ---------------------------------------------------------------------------
# Running
# ---------------------------------------------------------------------------

def run_one(args, cof, profile=False):
    """Runs a program under the cycle model. Returns a dict with the
    checksums and the counters of the cold and warm runs, or an error."""
    syms = coff_symbols(open(cof, "rb").read())
    mark, done = syms.get("_perf_mark"), syms.get("_perf_done")
    if mark is None or done is None:
        return {"error": "no _perf_mark/_perf_done in " + cof}
    d = os.path.dirname(cof)
    report, kprintf = os.path.join(d, "report.json"), os.path.join(d, "kprintf.txt")
    for f in (report, kprintf):
        if os.path.exists(f):
            os.unlink(f)
    cmd = [args.nuance_cli, "--no-video", "--perf",
           "--perf-mark", "%08X" % mark, "--break", "%08X" % done,
           "--frames", "1000000", "--timeout", str(args.timeout),
           "--kprintf", kprintf, "--report", report]
    if profile:
        cmd.append("--perf-profile")
    for opt in getattr(args, "perf_option", None) or []:
        cmd += ["--perf-option", opt]
    cmd.append(cof)
    if args.memcap and shutil.which("systemd-run"):
        cmd = ["systemd-run", "--user", "--scope", "-q", "-p", "MemoryMax=1G",
               "-p", "MemorySwapMax=0"] + cmd
    # Not captured: a broken program can make the emulator print without end.
    subprocess.run(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL)
    if not os.path.exists(report):
        return {"error": "no report from nuance-cli"}
    rep = json.load(open(report))
    if rep.get("result") != "breakpoint":
        return {"error": "run ended with %s" % rep.get("result")}
    text = open(kprintf).read() if os.path.exists(kprintf) else ""
    m = re.search(r"PERF ([0-9a-f]{8}) ([0-9a-f]{8})", text)
    if not m:
        return {"error": "no checksum in the kprintf output"}
    marks = rep["perf"]["marks"]
    if len(marks) != 5:
        return {"error": "%d marks, expected 5" % len(marks)}

    def region(a, b):
        return {k: marks[b][k] - marks[a][k] - (marks[1][k] - marks[0][k])
                for k in COUNTERS}
    out = {"cold_checksum": int(m.group(1), 16),
           "warm_checksum": int(m.group(2), 16),
           "cold": region(1, 2), "warm": region(3, 4)}
    if profile:
        out["profile"] = rep["perf"].get("profile", [])
        out["symbols"] = {k: v for k, v in syms.items()}
    return out


# ---------------------------------------------------------------------------
# run
# ---------------------------------------------------------------------------

def git_describe(path):
    try:
        return subprocess.run(["git", "-C", path, "describe", "--always",
                               "--dirty"], capture_output=True, text=True,
                              check=True).stdout.strip()
    except (subprocess.CalledProcessError, FileNotFoundError):
        return None


def cmd_run(args):
    tests = (args.tests.split(",") if args.tests else test_names()
             if args.tests is None else [])
    games = []
    if args.games_src:
        games = args.games.split(",") if args.games else game_names()
    elif args.games:
        die("--games needs --games-src")
    compilers = args.compilers.split(",")
    levels = args.levels.split(",")
    for c in compilers:
        if c not in COMPILERS:
            die("unknown compiler " + c)
    for t in tests:
        if not os.path.exists(os.path.join(TESTS, t + ".c")):
            die("no test " + t)
    for g in games:
        if g not in GAMES:
            die("no game " + g)
    out_dir = os.path.abspath(args.out)
    os.makedirs(out_dir, exist_ok=True)
    tc = Toolchains(args)
    jobs = [(t, c, l) for c in compilers for l in levels for t in tests]
    game_jobs = [(g, c, l) for c in compilers for l in levels for g in games]
    try:
        prepared = {}
        for g in games:
            try:
                prepared[g] = prepare_game(tc, os.path.abspath(args.games_src),
                                           out_dir, g)
            except (RuntimeError, subprocess.CalledProcessError) as e:
                die("game %s: %s" % (g, e))
        with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
            built = dict(zip(jobs, pool.map(
                lambda j: build_one(tc, out_dir, *j), jobs)))
            built.update(zip([("game",) + j for j in game_jobs], pool.map(
                lambda j: build_game(tc, out_dir, *j, prepared[j[0]],
                                     args.layouts),
                game_jobs)))
    finally:
        tc.close()

    def run_job(j):
        game = j[0] == "game"
        if game:
            j = j[1:]
        cof, size, err = built[("game",) + j if game else j]
        r = {"test": j[0], "compiler": j[1], "level": j[2]}
        if game:
            r["game"] = True
        if err:
            r["error"] = err
            return r
        r["size"] = size
        if COMPILERS[j[1]].get("size_only") or (game and
                                                 GAMES[j[0]].get("size_only")):
            # Code for local memory cannot run where the tests link; some
            # games are compared for size only.
            r["size_only"] = True
            return r
        if not game:
            r.update(run_one(args, cof))
            return r
        runs = []
        for c in cof:
            runs.append(run_one(args, c))
            if "error" in runs[-1]:
                r.update(runs[-1])
                return r
        r.update(runs[0])
        r["layouts"] = [{k: x[k] for k in ("cold", "warm")} for x in runs]
        for phase in ("cold", "warm"):
            r[phase] = {k: sum(x[phase][k] for x in runs) / len(runs)
                        for k in COUNTERS}
        if any((x["cold_checksum"], x["warm_checksum"])
               != (r["cold_checksum"], r["warm_checksum"]) for x in runs):
            r["error"] = "the layouts' checksums differ"
        return r

    with concurrent.futures.ThreadPoolExecutor(args.run_jobs) as pool:
        rows = list(pool.map(run_job, jobs + [("game",) + j
                                              for j in game_jobs]))

    # Checks: both runs agree, and with the expected value (the host's, or
    # the SDK's -O0 build's).
    by_key = {(r["test"], r["compiler"], r["level"]): r for r in rows}
    for r in rows:
        if "error" in r:
            continue
        if r.get("size_only"):
            r["ok"] = True
            continue
        problems = []
        if r.get("game"):
            # The game's two regions have checksums of their own.
            exp = GAMES[r["test"]]["expect"]
            r["expected"] = list(exp)
            got = (r["cold_checksum"], r["warm_checksum"])
            if got != tuple(exp):
                problems.append("checksums %08x %08x, expected %08x %08x"
                                % (got + tuple(exp)))
            r["ok"] = not problems
            if problems:
                r["problems"] = problems
            continue
        exp = expected_of(r["test"])
        if exp == "sdk":
            ref = by_key.get((r["test"], "sdk", "O0"))
            exp = ref.get("cold_checksum") if ref and "error" not in ref else None
        r["expected"] = exp
        if r["cold_checksum"] != r["warm_checksum"]:
            problems.append("cold and warm runs differ")
        if exp is None:
            problems.append("no expected checksum")
        elif r["cold_checksum"] != exp:
            problems.append("checksum %08x, expected %08x"
                            % (r["cold_checksum"], exp))
        r["ok"] = not problems
        if problems:
            r["problems"] = problems

    meta = {
        "date": datetime.datetime.now().isoformat(timespec="seconds"),
        "nuon_llvm": git_describe(ROOT),
        "clang": subprocess.run([tc.clang, "--version"], capture_output=True,
                                text=True).stdout.splitlines()[0],
        "sdk_toolchain": args.sdk_toolchain,
        "clang_flags": args.clang_flags or "",
        "nuance_cli": args.nuance_cli,
        "compilers": {c: COMPILERS[c]["label"] for c in compilers},
        "levels": levels,
        "games": {g: GAMES[g]["about"] for g in games},
    }
    data = {"meta": meta, "results": rows}
    json_path = args.json or os.path.join(out_dir, "results.json")
    with open(json_path, "w") as f:
        json.dump(data, f, indent=1)
    if args.save:
        name = "%s-%s.json" % (meta["date"][:10], meta["nuon_llvm"])
        os.makedirs(os.path.join(PERF, "results"), exist_ok=True)
        shutil.copy(json_path, os.path.join(PERF, "results", name))
    print_summary(data)
    bad = [r for r in rows if "error" in r or not r.get("ok")]
    for r in bad:
        print("FAIL %s %s -%s: %s" % (r["test"], r["compiler"], r["level"],
                                      r.get("error") or "; ".join(r["problems"])),
              file=sys.stderr)
    return 1 if bad else 0


# ---------------------------------------------------------------------------
# Summaries
# ---------------------------------------------------------------------------

def geomean(xs):
    xs = [x for x in xs if x and x > 0]
    return math.exp(sum(math.log(x) for x in xs) / len(xs)) if xs else None


def index(data, games=False):
    return {(r["test"], r["compiler"], r["level"]): r
            for r in data["results"]
            if "error" not in r and bool(r.get("game")) == games}


def comparisons(data, base="sdk", other="clang", phase="warm", games=False):
    """Per level, per test (or game): (base cycles / other cycles, base
    code / other code), both above 1 where `other` does better."""
    idx = index(data, games)
    tests = sorted({r["test"] for r in data["results"]
                    if bool(r.get("game")) == games})
    out = {}
    for level in data["meta"]["levels"]:
        rows = {}
        for t in tests:
            a, b = idx.get((t, base, level)), idx.get((t, other, level))
            if not a or not b:
                continue
            rows[t] = (a[phase]["cycles"] / b[phase]["cycles"]
                       if phase in a and phase in b else None,
                       a["size"]["code"] / b["size"]["code"],
                       a, b)
        out[level] = rows
    return out


def print_summary(data, base="sdk", other="clang"):
    comps = data["meta"]["compilers"]
    if base not in comps or other not in comps:
        for r in data["results"]:
            if "error" in r or r.get("size_only"):
                continue
            print("%-12s %-10s -%-3s %10d cycles %6d bytes %s" % (
                r["test"], r["compiler"], r["level"], r["warm"]["cycles"],
                r["size"]["code"], "ok" if r.get("ok") else "FAIL"))
        return
    for games in (False, True):
        comp = comparisons(data, base, other, games=games)
        names = sorted({t for rows in comp.values() for t in rows})
        if not names:
            continue
        if games:
            print()
            print("games: start-up, then the frames after it")
        print("%s over %s (above 1: %s is faster / smaller)"
              % (base, other, other))
        print("%-12s" % ("game" if games else "test")
              + "".join("  %-13s" % ("-" + l) for l in comp))
        for t in names:
            line = "%-12s" % t
            for level, rows in comp.items():
                if t in rows:
                    s, z, a, b = rows[t]
                    line += ("  %5.2f" % s if s else "      -") + " %5.2f%s " % (
                        z, " " if b.get("ok") else "!")
                else:
                    line += "  %-13s" % "-"
            print(line)
            if games and any(rows.get(t, (None,))[0] for rows in comp.values()):
                line = "%-12s" % "  start-up"
                for level, rows in comp.items():
                    if t in rows and rows[t][0]:
                        a, b = rows[t][2], rows[t][3]
                        line += "  %5.2f       " % (a["cold"]["cycles"]
                                                     / b["cold"]["cycles"])
                    else:
                        line += "  %-13s" % "-"
                print(line)
        if not games:
            line = "%-12s" % "geomean"
            for level, rows in comp.items():
                s = geomean([v[0] for v in rows.values()])
                z = geomean([v[1] for v in rows.values()])
                line += "  %5.2f %5.2f  " % (s or 0, z or 0)
            print(line)
        print("(each cell: speed ratio, code size ratio)")


def cmd_compare(args):
    old, new = json.load(open(args.old)), json.load(open(args.new))
    oi, ni = index(old), index(new)
    c = args.compiler
    print("%-12s %-4s %10s %10s %7s %7s %7s" % ("test", "lvl", "old cyc",
                                              "new cyc", "speed", "size", "ok"))
    for key in sorted(ni):
        t, comp, level = key
        if comp != c or key not in oi:
            continue
        a, b = oi[key], ni[key]
        print("%-12s %-4s %10d %10d %7.3f %7.3f %7s" % (
            t, level, a["warm"]["cycles"], b["warm"]["cycles"],
            a["warm"]["cycles"] / b["warm"]["cycles"],
            a["size"]["code"] / b["size"]["code"],
            "ok" if b.get("ok") else "FAIL"))
    for level in new["meta"]["levels"]:
        keys = [k for k in ni if k[1] == c and k[2] == level and k in oi]
        s = geomean([oi[k]["warm"]["cycles"] / ni[k]["warm"]["cycles"] for k in keys])
        z = geomean([oi[k]["size"]["code"] / ni[k]["size"]["code"] for k in keys])
        if s:
            print("geomean -%-3s speed %.3f size %.3f" % (level, s, z))


# ---------------------------------------------------------------------------
# profile
# ---------------------------------------------------------------------------

def cmd_profile(args):
    tc = Toolchains(args)
    out_dir = os.path.abspath(args.out)
    try:
        if args.test in GAMES:
            if not args.games_src:
                die("a game needs --games-src")
            prepared = prepare_game(tc, os.path.abspath(args.games_src),
                                    out_dir, args.test)
            cof, size, err = build_game(tc, out_dir, args.test, args.compiler,
                                        args.level, prepared)
            cof = cof and cof[0]
        else:
            cof, size, err = build_one(tc, out_dir, args.test,
                                       args.compiler, args.level)
    finally:
        tc.close()
    if err:
        die(err)
    r = run_one(args, cof, profile=True)
    if "error" in r:
        die(r["error"])
    funcs = sorted((v, k) for k, v in r["symbols"].items()
                   if k.startswith("_") and not k.startswith("__o"))
    addrs = [a for a, _ in funcs]
    import bisect
    per = {}
    total = 0
    for entry in r["profile"]:
        pc = int(entry[0], 16)
        i = bisect.bisect_right(addrs, pc) - 1
        name = funcs[i][1] if i >= 0 else "?"
        c = per.setdefault(name, [0, 0, 0, 0])
        for k, v in enumerate(entry[1:5]):
            c[k] += v
        total += entry[1]
    print("%s %s -%s: warm run %d cycles; whole program %d cycles, %d bytes "
          "of test code" % (args.test, args.compiler, args.level,
                            r["warm"]["cycles"], total, size["code"]))
    print("  %-28s %10s %6s %10s %10s %10s" % ("function", "cycles", "",
                                               "packets", "i-stall",
                                               "d-stall"))
    for name, c in sorted(per.items(), key=lambda x: -x[1][0]):
        if c[0] * 200 < total:
            break
        print("  %-28s %10d %5.1f%% %10d %10d %10d" % (
            name, c[0], 100.0 * c[0] / total, c[1],
            c[2] if len(c) > 2 else 0, c[3] if len(c) > 3 else 0))
    return 0


# ---------------------------------------------------------------------------
# expect
# ---------------------------------------------------------------------------

def cmd_expect(args):
    tests = args.tests.split(",") if args.tests else test_names()
    cc = os.environ.get("CC", "cc")
    with tempfile.TemporaryDirectory() as tmp:
        for t in tests:
            path = os.path.join(TESTS, t + ".c")
            text = open(path).read()
            if re.search(r"PERF_EXPECT\s+sdk", text):
                print("%-12s checked against the SDK's -O0 build" % t)
                continue
            exe = os.path.join(tmp, t)
            subprocess.run([cc, "-O1", "-DPERF_HOST", "-I" + HARNESS,
                            os.path.join(HARNESS, "main.c"), path, "-o", exe],
                           check=True)
            value = subprocess.run([exe], capture_output=True, text=True,
                                   check=True).stdout.strip()
            new = re.sub(r"PERF_EXPECT\s+\w+", "PERF_EXPECT " + value, text, count=1)
            if new != text:
                open(path, "w").write(new)
            print("%-12s %s" % (t, value))
    return 0


# ---------------------------------------------------------------------------

def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run")
    r.add_argument("--tools", default=os.path.join(ROOT, "build", "bin"))
    r.add_argument("--nuance-cli", default=shutil.which("nuance-cli"))
    r.add_argument("--compilers", default="sdk,clang")
    r.add_argument("--levels", default=",".join(LEVELS))
    r.add_argument("--tests", help="tests to run; '' for none")
    r.add_argument("--games-src",
                   help="the directory of the games' archives, to run them")
    r.add_argument("--games")
    r.add_argument("--perf-option", action="append",
                   help="a cycle model option (nuance-cli --perf-option), "
                   "for experiments")
    r.add_argument("--layouts", type=int,
                   help="link orders to average a game's time over")
    r.add_argument("--out", default=os.path.join(ROOT, "perf-build"))
    r.add_argument("--json")
    r.add_argument("--save", action="store_true")
    r.add_argument("--sdk-toolchain", choices=["win32", "linux"],
                   default="win32")
    r.add_argument("--clang-flags",
                   help="more options for clang, for experiments")
    r.add_argument("--jobs", type=int, default=8)
    r.add_argument("--run-jobs", type=int, default=3)
    r.add_argument("--timeout", type=int, default=600)
    r.add_argument("--no-memcap", dest="memcap", action="store_false")
    c = sub.add_parser("compare")
    c.add_argument("old")
    c.add_argument("new")
    c.add_argument("--compiler", default="clang")
    f = sub.add_parser("profile")
    f.add_argument("test")
    f.add_argument("--compiler", default="clang")
    f.add_argument("--level", default="O2")
    f.add_argument("--tools", default=os.path.join(ROOT, "build", "bin"))
    f.add_argument("--nuance-cli", default=shutil.which("nuance-cli"))
    f.add_argument("--out", default=os.path.join(ROOT, "perf-build"))
    f.add_argument("--sdk-toolchain", choices=["win32", "linux"],
                   default="win32")
    f.add_argument("--clang-flags")
    f.add_argument("--games-src")
    f.add_argument("--timeout", type=int, default=600)
    f.add_argument("--no-memcap", dest="memcap", action="store_false")
    e = sub.add_parser("expect")
    e.add_argument("--tests")
    p = sub.add_parser("report")
    p.add_argument("results")
    p.add_argument("--wiki")
    p.add_argument("--history")
    args = ap.parse_args()
    if args.cmd == "run":
        if not args.nuance_cli:
            die("no nuance-cli: give --nuance-cli")
        args.nuance_cli = os.path.abspath(args.nuance_cli)
        return cmd_run(args)
    if args.cmd == "profile":
        if not args.nuance_cli:
            die("no nuance-cli: give --nuance-cli")
        args.nuance_cli = os.path.abspath(args.nuance_cli)
        return cmd_profile(args)
    if args.cmd == "compare":
        return cmd_compare(args)
    if args.cmd == "expect":
        return cmd_expect(args)
    if args.cmd == "report":
        import perfreport
        return perfreport.main(args)
    return 1


if __name__ == "__main__":
    sys.exit(main())
