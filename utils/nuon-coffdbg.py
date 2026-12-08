#!/usr/bin/env python3
"""Write the debugging information a NUON program kept as C declarations.

mgcc writes COFF debugging information (with -g): structures, unions,
enumerations and typedefs with their members, and every function and
variable with its type, a function's parameters and locals among them. For
each source file named in the symbol table, this writes OUTDIR/<file>.h
with the types it defined, its functions (with address and size, parameters
and locals as comments) and its variables. C++ names are demangled with the
SDK's c++filt if --cxxfilt is given.

usage: nuon-coffdbg.py [--cxxfilt PATH] PROGRAM OUTDIR
"""
import argparse
import collections
import os
import re
import struct
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nuondecomp as nd  # noqa: E402

C_AUTO, C_EXT, C_STAT, C_REG, C_LABEL = 1, 2, 3, 4, 6
C_MOS, C_ARG, C_STRTAG, C_MOU, C_UNTAG, C_TPDEF = 8, 9, 10, 11, 12, 13
C_ENTAG, C_MOE, C_REGPARM, C_FIELD = 15, 16, 17, 18
C_BLOCK, C_FCN, C_EOS, C_FILE = 100, 101, 102, 103

BASIC = ["", "void", "char", "short", "int", "long", "float", "double",
         "struct", "union", "enum", "", "unsigned char", "unsigned short",
         "unsigned int", "unsigned long"]
DT_PTR, DT_FCN, DT_ARY = 1, 2, 3


class Sym:
    def __init__(self, index, name, value, secnum, type_, sclass, aux):
        self.index = index
        self.name = name
        self.value = value
        self.secnum = secnum
        self.type = type_
        self.sclass = sclass
        self.aux = aux

    def aux_u16(self, off):
        return struct.unpack(">H", self.aux[off:off + 2])[0] if self.aux \
            else 0

    def aux_u32(self, off):
        return struct.unpack(">I", self.aux[off:off + 4])[0] if self.aux \
            else 0


def read_symbols(data):
    _, img = nd.coff_image(data)
    _, _, _, symptr, nsyms, _, _ = struct.unpack(">HHIIIHH", img[:20])
    strtab = symptr + 18 * nsyms
    syms = {}
    order = []
    i = 0
    while i < nsyms:
        p = symptr + 18 * i
        if struct.unpack(">I", img[p:p + 4])[0] == 0:
            so = strtab + struct.unpack(">I", img[p + 4:p + 8])[0]
            name = img[so:img.index(b"\0", so)].decode("latin-1")
        else:
            name = img[p:p + 8].split(b"\0")[0].decode("latin-1")
        value, secnum, type_ = struct.unpack(">Ihh", img[p + 8:p + 16])
        sclass, numaux = img[p + 16], img[p + 17]
        aux = img[p + 18:p + 36] if numaux else b""
        if sclass == C_FILE and numaux:
            if aux[:4] == b"\0\0\0\0":
                so = strtab + struct.unpack(">I", aux[4:8])[0]
                name = img[so:img.index(b"\0", so)].decode("latin-1")
            else:
                name = aux.split(b"\0")[0].decode("latin-1")
        s = Sym(i, name, value, secnum, type_ & 0xFFFF, sclass, aux)
        syms[i] = s
        order.append(s)
        i += 1 + numaux
    return syms, order


def c_name(name):
    """C names have a leading underscore in the symbol table."""
    return name[1:] if name.startswith("_") else name


class Writer:
    def __init__(self, syms, demangle):
        self.syms = syms
        self.demangle = demangle

    def base(self, sym):
        t = sym.type & 15
        if t in (8, 9, 10):
            tag = self.syms.get(sym.aux_u32(0))
            name = c_name(tag.name) if tag else "?"
            if name.startswith("$_"):
                name = "anon" + name[1:]
            return "%s %s" % (BASIC[t], name)
        return BASIC[t] or "int"

    def decl(self, sym, name):
        """A C declaration of name with sym's type."""
        t = sym.type >> 4
        dims = [sym.aux_u16(8 + 2 * k) for k in range(4)]
        d = name
        while t:
            kind = t & 3
            t >>= 2
            if kind == DT_PTR:
                d = "*" + d
            elif kind == DT_FCN:
                d = ("(%s)" % d if d.startswith("*") else d) + "()"
            elif kind == DT_ARY:
                n = dims.pop(0) if dims else 0
                d = ("(%s)" % d if d.startswith("*") else d) + \
                    "[%s]" % (n or "")
        return "%s %s" % (self.base(sym), d)

    def is_function(self, sym):
        return ((sym.type >> 4) & 3) == DT_FCN


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--cxxfilt")
    ap.add_argument("program")
    ap.add_argument("outdir")
    args = ap.parse_args()
    with open(args.program, "rb") as f:
        data = f.read()
    coff = nd.Coff(args.program, data)
    syms, order = read_symbols(data)

    names = sorted({s.name for s in order if "__" in s.name})
    demangled = {}
    if args.cxxfilt and names:
        out = subprocess.run([args.cxxfilt], input="\n".join(names),
                             capture_output=True, text=True).stdout
        demangled = dict(zip(names, out.splitlines()))
    w = Writer(syms, demangled)

    files = collections.OrderedDict()
    current = None
    i = 0
    while i < len(order):
        s = order[i]
        if s.sclass == C_FILE:
            current = files.setdefault(s.name, [])
            i += 1
            continue
        if current is None:
            i += 1
            continue
        if s.sclass in (C_STRTAG, C_UNTAG, C_ENTAG):
            kind = {C_STRTAG: "struct", C_UNTAG: "union",
                    C_ENTAG: "enum"}[s.sclass]
            name = c_name(s.name)
            if name.startswith("$_"):
                name = "anon" + name[1:]
            body = []
            i += 1
            while i < len(order) and order[i].sclass != C_EOS:
                m = order[i]
                if m.sclass == C_MOE:
                    body.append("\t%s = %d," % (c_name(m.name), m.value))
                elif m.sclass == C_FIELD:
                    body.append("\t%s : %d;\t/* bit %d */"
                                % (w.decl(m, c_name(m.name)),
                                   m.aux_u16(6), m.value))
                else:
                    body.append("\t%s;\t/* +%d */"
                                % (w.decl(m, c_name(m.name)), m.value))
                i += 1
            current.append("%s %s {\t/* %d bytes */\n%s\n};" % (
                kind, name, s.aux_u16(6), "\n".join(body)))
            i += 1
            continue
        if s.sclass == C_TPDEF:
            current.append("typedef %s;" % w.decl(s, c_name(s.name)))
        elif s.sclass in (C_EXT, C_STAT) and s.secnum > 0 and \
                w.is_function(s):
            sec = coff.sections[s.secnum - 1]
            # The demangled name has the parameter types; the parameters
            # follow with their names.
            shown = re.sub(r"\(.*\)( const)?$", r"\1",
                           demangled.get(s.name, c_name(s.name)))
            params, local = [], []
            j = i + 1
            depth = 0
            while j < len(order) and order[j].sclass not in (C_EXT, C_STAT,
                                                              C_FILE) or \
                    (j < len(order) and order[j].sclass == C_STAT and
                     depth > 0):
                q = order[j]
                if q.sclass == C_FCN and q.name == ".ef":
                    break
                if q.sclass == C_BLOCK:
                    depth += 1 if q.name == ".bb" else -1
                elif q.sclass in (C_ARG, C_REGPARM):
                    params.append(w.decl(q, c_name(q.name)))
                elif q.sclass in (C_AUTO, C_REG) or \
                        (q.sclass == C_STAT and depth > 0):
                    where = {C_AUTO: "fp%+d" % (q.value - (1 << 32)
                                                if q.value & 0x80000000
                                                else q.value),
                             C_REG: "r%d" % q.value,
                             C_STAT: "static"}[q.sclass]
                    local.append("\t%s;\t/* %s */"
                                 % (w.decl(q, c_name(q.name)), where))
                j += 1
            ret = w.decl(s, "")
            ret = ret.replace("()", "", 1).strip()
            current.append("/* %s $%08x, %d bytes%s */\n%s%s %s(%s);%s" % (
                sec.name, s.value, s.aux_u32(4),
                "" if s.sclass == C_EXT else ", static",
                "" if s.sclass == C_EXT else "static ", ret, shown,
                ", ".join(params) or "void",
                ("\n/* locals:\n%s\n*/" % "\n".join(local)) if local else ""))
        elif s.sclass in (C_EXT, C_STAT) and s.secnum > 0 and \
                s.type and not s.name.startswith("."):
            sec = coff.sections[s.secnum - 1]
            current.append("%s%s;\t/* %s $%08x */" % (
                "" if s.sclass == C_EXT else "static ",
                w.decl(s, demangled.get(s.name, c_name(s.name))),
                sec.name, s.value))
        i += 1

    os.makedirs(args.outdir, exist_ok=True)
    written = 0
    for name, items in files.items():
        if not items:
            continue
        base = re.sub(r"[^A-Za-z0-9_.-]", "_", os.path.basename(
            name.replace("\\", "/")))
        with open(os.path.join(args.outdir, base + ".h"), "w") as f:
            f.write("/* Declarations from the debugging information of %s,"
                    " written by\n   nuon-coffdbg.py. A reference, not a"
                    " header to compile: C++\n   functions are written as"
                    " C, with their this parameter. */\n\n" % name)
            seen = set()
            for item in items:
                if item not in seen:
                    seen.add(item)
                    f.write(item + "\n\n")
        written += 1
    print("%d files" % written)


if __name__ == "__main__":
    main()
