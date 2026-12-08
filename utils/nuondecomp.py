"""Shared code for the NUON matching-decompilation tools.

Reads VM Labs COFF objects, executables (plain or wrapped in a signed "Bles"
nuon.run) and archives; splits objects into functions; compares a rebuilt
object with the original; and runs the original SDK tools.

Used by nuon-libmatch.py and nuon-sigscan.py.
"""
import os
import re
import struct
import subprocess

STYP_TEXT = 0x20
C_EXT, C_STAT, C_LABEL = 2, 3, 6
N_UNDEF, N_ABS, N_DEBUG = 0, -1, -2

# COFF relocation kinds (the high byte of the type). Kind 0 is a 32-bit data
# word; the others relocate fields of an instruction, which with its prefix
# fits in 8 bytes.
RELOC_DATA32 = 0x00

# Labels gcc 2.95 writes that aren't functions or objects: L123, LC0, LBB4,
# LEHB12 and LEHE12 (exception regions), and its marker symbols.
INTERNAL_LABEL = re.compile(r"^(L[A-Z]*\d+|gcc2_compiled\.|___gnu_compiled_"
                            r"(c|cplusplus))$")


class Section:
    def __init__(self, index, name, paddr, vaddr, size, flags, data):
        self.index = index      # 1-based COFF section number
        self.name = name
        self.paddr = paddr
        self.vaddr = vaddr
        self.size = size
        self.flags = flags
        self.data = data        # bytes, or None for NOBITS
        self.relocs = []        # Reloc, offsets relative to the section

    @property
    def is_text(self):
        return bool(self.flags & STYP_TEXT)


class Symbol:
    def __init__(self, name, value, secnum, sclass):
        self.name = name
        self.value = value      # relative to its section for defined symbols
        self.secnum = secnum
        self.sclass = sclass


class Reloc:
    def __init__(self, offset, kind, target, addend):
        self.offset = offset
        self.kind = kind
        self.target = target    # symbol name, or "<section>" for local ones
        self.addend = addend

    def key(self):
        return (self.offset, self.kind, self.target, self.addend)

    @property
    def width(self):
        """Bytes this relocation may change, from its offset."""
        return 4 if self.kind == RELOC_DATA32 else 8


class Coff:
    def __init__(self, name, data):
        self.name = name
        if data[:4] == b"Bles":
            # A signed executable: the COFF image's offset is at 0x52.
            data = data[struct.unpack(">H", data[0x52:0x54])[0]:]
        (self.magic, nscns, _, symptr, nsyms, opthdr,
         self.fflags) = struct.unpack(">HHIIIHH", data[:20])
        if self.magic not in (0x0120, 0x0121):
            raise ValueError("%s: not a NUON COFF file (magic %04x)"
                             % (name, self.magic))
        self.is_object = self.magic == 0x0121
        self.sections = []
        off = 20 + opthdr
        rel = []
        for i in range(nscns):
            (sname, paddr, vaddr, size, scnptr, relptr, _, nreloc, _,
             flags) = struct.unpack(">8sIIIIIIIII", data[off:off + 44])
            sname = sname.split(b"\0")[0].decode("latin-1")
            body = data[scnptr:scnptr + size] if scnptr else None
            self.sections.append(Section(i + 1, sname, paddr, vaddr, size,
                                         flags, body))
            rel.append((relptr, nreloc))
            off += 44
        self.symbols = []           # defined and undefined, no debug ones
        index_names = {}
        strtab = symptr + 18 * nsyms
        i = 0
        while i < nsyms:
            p = symptr + 18 * i
            if struct.unpack(">I", data[p:p + 4])[0] == 0:
                so = strtab + struct.unpack(">I", data[p + 4:p + 8])[0]
                sname = data[so:data.index(b"\0", so)].decode("latin-1")
            else:
                sname = data[p:p + 8].split(b"\0")[0].decode("latin-1")
            value, secnum = struct.unpack(">Ih", data[p + 8:p + 14])
            sclass, numaux = data[p + 16], data[p + 17]
            index_names[i] = sname
            i += 1 + numaux
            if secnum == N_DEBUG or sclass not in (C_EXT, C_STAT, C_LABEL):
                continue
            if 0 < secnum <= nscns:
                # In an object, values count from the section's load
                # address (zero); in an executable they are run addresses.
                sec = self.sections[secnum - 1]
                value -= sec.paddr if self.is_object else sec.vaddr
            self.symbols.append(Symbol(sname, value, secnum, sclass))
        for sec, (relptr, nreloc) in zip(self.sections, rel):
            for r in range(nreloc):
                p = relptr + 14 * r
                vaddr, sym, rtype, addend = struct.unpack(
                    ">IIHi", data[p:p + 14])
                if rtype & 0xFF == 1:
                    target = "<%s>" % self.sections[sym - 1].name
                else:
                    target = index_names.get(sym, "?%d" % sym)
                sec.relocs.append(Reloc(vaddr - sec.paddr, rtype >> 8,
                                        target, addend))

    def section(self, name):
        for s in self.sections:
            if s.name == name:
                return s
        return None

    def defined_symbols(self):
        """Named symbols defined in a section, minus the section symbols
        and the compiler's internal labels."""
        names = {s.name for s in self.sections}
        return [s for s in self.symbols
                if s.secnum > 0 and s.sclass in (C_EXT, C_STAT)
                and s.name not in names
                and not (s.sclass == C_STAT and INTERNAL_LABEL.match(s.name))]


def read_archive(data):
    """Returns [(member name, bytes)] of a Unix ar archive."""
    if data[:8] != b"!<arch>\n":
        raise ValueError("not an ar archive")
    members = []
    longnames = b""
    off = 8
    while off + 60 <= len(data):
        hdr = data[off:off + 60]
        name = hdr[:16].decode("latin-1").rstrip()
        size = int(hdr[48:58].decode("latin-1").strip())
        body = data[off + 60:off + 60 + size]
        off += 60 + size + (size & 1)
        if name in ("/", "__.SYMDEF", "__.SYMDEF SORTED", "/SYM64/"):
            continue
        if name == "//":
            longnames = body
            continue
        if name.startswith("/") and name[1:].isdigit():
            start = int(name[1:])
            end = longnames.index(b"\n", start)
            name = longnames[start:end].decode("latin-1")
        elif name.startswith("#1/"):
            n = int(name[3:])
            name, body = body[:n].rstrip(b"\0").decode("latin-1"), body[n:]
        members.append((name.rstrip("/"), body))
    return members


class Function:
    def __init__(self, name, section, start, end, glob):
        self.name = name
        self.section = section
        self.start = start
        self.end = end
        self.glob = glob

    @property
    def size(self):
        return self.end - self.start

    def body(self):
        return self.section.data[self.start:self.end]

    def relocs(self):
        return [r for r in self.section.relocs
                if self.start <= r.offset < self.end]


def functions(coff):
    """Splits each code section of an object at its named symbols."""
    out = []
    for sec in coff.sections:
        if not sec.is_text or not sec.data:
            continue
        syms = sorted((s for s in coff.defined_symbols()
                       if s.secnum == sec.index),
                      key=lambda s: (s.value, s.sclass != C_EXT))
        starts = []
        for s in syms:
            if not starts or starts[-1].value != s.value:
                starts.append(s)
        for i, s in enumerate(starts):
            end = starts[i + 1].value if i + 1 < len(starts) else sec.size
            if end > s.value:
                out.append(Function(s.name, sec, s.value, end,
                                    s.sclass == C_EXT))
    return out


def masked(body, relocs, start):
    """The function's bytes with relocated fields cleared, and the mask."""
    mask = bytearray(b"\xff" * len(body))
    for r in relocs:
        for i in range(r.offset - start, min(r.offset - start + r.width,
                                             len(body))):
            mask[i] = 0
    return bytes(b & m for b, m in zip(body, mask)), bytes(mask)


# Comparing a rebuilt object with the original.

MATCH = "match"
PAD = "pad"          # only alignment padding at a section's end differs
DIFF = "diff"


def _sym_table(coff):
    return sorted((s.name, coff.sections[s.secnum - 1].name, s.value,
                   s.sclass) for s in coff.defined_symbols())


def _pad_only(a, b):
    """True if two equal-sized sections differ only in alignment padding.

    The VM Labs tools pad with whatever is in memory: at the end of a
    section one side can hold junk where the other has zeros, and in a data
    section, between a string's terminating zero and the next 4-byte
    boundary, both can."""
    if a.size != b.size or a.data is None or b.data is None:
        return False
    diffs = [i for i in range(a.size) if a.data[i] != b.data[i]]
    if not diffs:
        return False
    runs = []
    for i in diffs:
        if runs and runs[-1][1] == i:
            runs[-1][1] = i + 1
        else:
            runs.append([i, i + 1])
    for start, end in runs:
        zeros = (all(x == 0 for x in a.data[start:end])
                 or all(x == 0 for x in b.data[start:end]))
        if start >= a.size - 16 and zeros:
            continue
        # A gap after a string: zeros (or junk) from just after a zero byte
        # up to the next 4-byte boundary.
        if a.is_text:
            return False
        gap = start
        while gap > 0 and a.data[gap - 1] == 0 and b.data[gap - 1] == 0 \
                and gap % 4:
            gap -= 1
        if gap == start and (start == 0 or a.data[start - 1] != 0):
            return False
        if end > (gap + 4) // 4 * 4:
            return False
    return True


def compare(rebuilt, original):
    """Returns (status, notes, {function name: bool}) for two objects."""
    notes = []
    status = MATCH
    names_a = [s.name for s in rebuilt.sections]
    names_b = [s.name for s in original.sections]
    if names_a != names_b:
        notes.append("sections %s, original %s" % (names_a, names_b))
        status = DIFF
    for sa in rebuilt.sections:
        sb = original.section(sa.name)
        if sb is None:
            continue
        if [r.key() for r in sa.relocs] != [r.key() for r in sb.relocs]:
            notes.append("%s: relocations differ" % sa.name)
            status = DIFF
        if sa.size != sb.size:
            notes.append("%s: size %d, original %d"
                         % (sa.name, sa.size, sb.size))
            status = DIFF
        elif sa.data != sb.data:
            if _pad_only(sa, sb):
                notes.append("%s: padding differs" % sa.name)
                if status == MATCH:
                    status = PAD
            else:
                notes.append("%s: contents differ" % sa.name)
                status = DIFF
    if _sym_table(rebuilt) != _sym_table(original):
        notes.append("symbols differ")
        status = DIFF
    funcs = {}
    fa = {f.name: f for f in functions(rebuilt)}
    for f in functions(original):
        g = fa.get(f.name)
        funcs[f.name] = bool(
            g and g.section.name == f.section.name and g.size == f.size
            and (g.body() == f.body()
                 or _pad_only(g.section, f.section))
            and [(r.offset - g.start, r.kind, r.target, r.addend)
                 for r in g.relocs()]
            == [(r.offset - f.start, r.kind, r.target, r.addend)
                for r in f.relocs()])
    return status, notes, funcs


# Running the original SDK tools.

class Sdk:
    """The VM Labs tools from one SDK tree, with VMLABS pointing at the
    reference tree whose headers and libraries are matched.

    The repackaged SDK has two builds of the tools: "linux" (cc1 of
    28 Mar 2001, llama of 5 Jun 2001, from VM Labs' Linux SDK) and "win32"
    (cc1 of 13 Aug 2001, llama of 20 Sep 2001, from SDK release 2), which is
    run with Wine.

    Wine runs without a display, in $NUON_WINEPREFIX if set (else Wine's
    default prefix), and its server is kept running for a minute after each
    tool: starting a prefix takes seconds, a tool run a fraction of one."""

    def __init__(self, tools_sdk, ref):
        self.tools_vmlabs = os.path.join(tools_sdk, "vmlabs")
        self.ref = ref
        if not os.path.exists(os.path.join(self.tools_vmlabs, "bin", "linux",
                                           "mgcc-real")):
            raise SystemExit("no SDK tools in %s" % self.tools_vmlabs)
        specs = os.path.join(ref, "lib", "specs")
        if not os.path.exists(specs):
            raise SystemExit("%s is missing: copy it from the SDK's "
                             "vmlabs/lib" % specs)
        with open(specs) as f:
            self._specs = f.read()
        self._wine_specs = None
        self._wine_running = False

    def _env(self, toolchain):
        env = dict(os.environ)
        if toolchain == "win32":
            env["VMLABS"] = win_path(self.ref)
            env["WINEPATH"] = win_path(self.bindir(toolchain))
            env["WINEDEBUG"] = "-all"
            if os.environ.get("NUON_WINEPREFIX"):
                env["WINEPREFIX"] = os.environ["NUON_WINEPREFIX"]
            env["WINEDLLOVERRIDES"] = "mscoree,mshtml=;winemenubuilder.exe=d"
            env.pop("DISPLAY", None)
            env.pop("WAYLAND_DISPLAY", None)
        else:
            env["VMLABS"] = self.ref
            env["PATH"] = self.bindir(toolchain) + os.pathsep + env["PATH"]
        return env

    def bindir(self, toolchain):
        return os.path.join(self.tools_vmlabs, "bin", toolchain)

    def _tool(self, toolchain, name):
        if toolchain == "win32":
            return ["wine", os.path.join(self.bindir(toolchain),
                                         name + ".exe")]
        return [os.path.join(self.bindir(toolchain), name)]

    def _start_wine(self):
        if not self._wine_running:
            env = self._env("win32")
            # The services wineboot starts outlive it: they must not
            # inherit pipes that anyone waits on.
            quiet = dict(stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                         stderr=subprocess.DEVNULL)
            subprocess.run(["wineserver", "-p60"], env=env, **quiet)
            subprocess.run(["wine", "wineboot", "-i"], env=env, **quiet)
            self._wine_running = True

    def run(self, args, cwd, toolchain="linux"):
        if toolchain == "win32":
            self._start_wine()
        r = subprocess.run(args, cwd=cwd, env=self._env(toolchain),
                           capture_output=True, text=True, errors="replace")
        return r.returncode, r.stdout + r.stderr

    def compile_c(self, src, out, flags, cwd, cxx=False, toolchain="linux"):
        if toolchain == "win32":
            # What mgcc.bat does: the specs file, prefixed with vmlabsdir.
            if self._wine_specs is None:
                import tempfile
                fd, self._wine_specs = tempfile.mkstemp(suffix=".specs")
                with os.fdopen(fd, "w") as f:
                    f.write("*vmlabsdir:\n%s\n\n%s" % (
                        win_path(self.ref).replace("\\", "/"),
                        self._specs))
            flags = [win_flag(f) for f in flags]
            return self.run(self._tool(toolchain, "mg++-real" if cxx
                                       else "mgcc-real")
                            + ["-specs=" + win_path(self._wine_specs)]
                            + flags + ["-c", src, "-o", win_path(out)],
                            cwd, toolchain)
        return self.run([os.path.join(self.bindir(toolchain),
                                      "mg++" if cxx else "mgcc")]
                        + flags + ["-c", src, "-o", out], cwd, toolchain)

    def assemble(self, src, out, flags, cwd, toolchain="linux"):
        if toolchain == "win32":
            flags = [win_flag(f) for f in flags]
            out = win_path(out)
        return self.run(self._tool(toolchain, "llama") + flags
                        + ["-o", out, src], cwd, toolchain)

    def close(self):
        if self._wine_specs:
            os.unlink(self._wine_specs)
            self._wine_specs = None


def win_path(path):
    """A Unix path as Wine's Z: drive sees it."""
    return "Z:" + os.path.abspath(path).replace("/", "\\")


def win_flag(flag):
    if flag.startswith("-I") and flag[2:].startswith("/"):
        return "-I" + win_path(flag[2:])
    return flag


# Disassembling and assembling with nuon-llvm.

def run_tool(args, cwd=None):
    r = subprocess.run(args, cwd=cwd, capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError("%s failed:\n%s" % (os.path.basename(args[0]),
                                               r.stderr[-3000:]))
    return r.stdout


def elf_section(path, name):
    """The contents of a section of a big-endian ELF32 file."""
    with open(path, "rb") as f:
        d = f.read()
    shoff, = struct.unpack(">I", d[32:36])
    shentsize, shnum, shstrndx = struct.unpack(">HHH", d[46:52])
    secs = [struct.unpack(">IIIIIIIIII",
                          d[shoff + i * shentsize:shoff + i * shentsize + 40])
            for i in range(shnum)]
    strtab = secs[shstrndx][4]
    for s in secs:
        n = d[strtab + s[0]:d.index(b"\0", strtab + s[0])].decode()
        if n == name:
            return d[s[4]:s[4] + s[5]]
    return None


def disassemble(tools, raw, vaddr, work):
    """Disassembles code at vaddr with llvm-objdump. Returns a list of
    (offset, size, text), text being the packet's lines (None where the
    bytes are not an instruction)."""
    with open(os.path.join(work, "raw.bin"), "wb") as f:
        f.write(raw)
    with open(os.path.join(work, "wrap.s"), "w") as f:
        f.write("\t.text\n\t.incbin \"raw.bin\"\n")
    run_tool([os.path.join(tools, "llvm-mc"), "-triple=nuon",
              "-filetype=obj", "-o", "wrap.o", "wrap.s"], cwd=work)
    out = run_tool([os.path.join(tools, "llvm-objdump"), "-d", "-z",
                    "--no-show-raw-insn", "--adjust-vma=0x%x" % vaddr,
                    "wrap.o"], cwd=work)
    items = []
    for line in out.splitlines():
        m = re.match(r"^\s*([0-9a-f]+):\s*(.*)$", line)
        if m:
            text = m.group(2).strip()
            items.append([int(m.group(1), 16) - vaddr,
                          None if text.startswith("<unknown>") else [text]])
        elif items and items[-1][1] is not None and \
                (line.startswith("\t") or line.startswith("}")):
            items[-1][1].append(line.strip("\n"))
    result = []
    for i, (off, lines) in enumerate(items):
        end = items[i + 1][0] if i + 1 < len(items) else len(raw)
        result.append((off, end - off, "\n".join(lines) if lines else None))
    return result


def assemble_section(tools, source, work, name="code"):
    """Assembles source with llvm-mc in exact-encoding mode; returns the
    bytes of the section called name."""
    obj = os.path.join(work, "asm.o")
    run_tool([os.path.join(tools, "llvm-mc"), "-triple=nuon",
              "-filetype=obj", "-nuon-exact-encoding", "-o", obj,
              os.path.abspath(source)], cwd=os.path.dirname(
                  os.path.abspath(source)))
    return elf_section(obj, name)


def coff_image(data):
    """(offset of the COFF image in the file, image) for a COFF file or a
    signed nuon.run."""
    base = 0
    if data[:4] == b"Bles":
        base = struct.unpack(">H", data[0x52:0x54])[0]
    return base, data[base:]


def section_file_offsets(data):
    """{section name: (file offset, size)} of the sections with contents."""
    base, img = coff_image(data)
    _, nscns, _, _, _, opthdr, _ = struct.unpack(">HHIIIHH", img[:20])
    out = {}
    off = 20 + opthdr
    for _ in range(nscns):
        name, _, _, size, scnptr = struct.unpack(">8sIIII", img[off:off + 24])
        name = name.split(b"\0")[0].decode("latin-1")
        if scnptr:
            out[name] = (base + scnptr, size)
        off += 44
    return out


def code_ranges(items, data, min_size=512, min_returns=2, max_gap=64):
    """[(start, end)] of the stretches of a section that look like code,
    for programs that keep data in their code section. A run is a series
    of packets that all decode, with no 16 zero bytes in a row; runs of at
    least 64 bytes with an rts that are less than max_gap bytes apart
    (alignment padding) are joined, and a stretch
    is kept if it is at least min_size bytes long and holds at least
    min_returns rts. items is disassemble()'s output. What is not kept
    stays data, so a stretch missed costs nothing but source."""
    runs = []
    start = None
    returns = 0
    for off, size, text in items:
        zero = data[off:off + 16] == b"\0" * 16
        if text is None or zero:
            if start is not None:
                runs.append([start, off, returns])
            start = None
            returns = 0
            continue
        if start is None:
            start = off
        if re.search(r"\brts\b", text):
            returns += 1
    if start is not None and items:
        runs.append([start, items[-1][0] + items[-1][1], returns])
    # Data decodes in short runs: only runs that look like code by
    # themselves are joined.
    runs = [r for r in runs if r[1] - r[0] >= 64 and r[2] >= 1]
    merged = []
    for r in runs:
        if merged and r[0] - merged[-1][1] <= max_gap:
            merged[-1][1] = r[1]
            merged[-1][2] += r[2]
        else:
            merged.append(r)
    return [(b, e) for b, e, n in merged
            if e - b >= min_size and n >= min_returns]
