#!/usr/bin/env python3
"""Print a VM Labs COFF file as text, for FileCheck."""
import struct
import sys


def main(path):
    d = open(path, "rb").read()
    magic, nscns, _, symptr, nsyms, opthdr, flags = struct.unpack(">HHIIIHH", d[:20])
    print("magic %04x flags %04x sections %d symbols %d" % (magic, flags, nscns, nsyms))
    strtab = symptr + 18 * nsyms
    off = 20 + opthdr
    for i in range(nscns):
        (name, paddr, vaddr, size, scnptr, relptr, lnnoptr, nreloc, nlnno,
         sflags) = struct.unpack(">8sIIIIIIIII", d[off:off + 44])
        print("section %d %s paddr %08x vaddr %08x size %x flags %08x relocs %d" %
              (i + 1, name.rstrip(b"\0").decode(), paddr, vaddr, size, sflags, nreloc))
        if scnptr:
            data = d[scnptr:scnptr + size]
            for o in range(0, len(data), 16):
                print("  data %04x %s" % (o, data[o:o + 16].hex()))
        for r in range(nreloc):
            va, sym, typ, add = struct.unpack(">IIHi", d[relptr + 14 * r:relptr + 14 * r + 14])
            print("  reloc %08x sym %d type %04x addend %d" % (va, sym, typ, add))
        off += 44
    i = 0
    while i < nsyms:
        o = symptr + 18 * i
        raw, value, scnum, typ, sclass, naux = struct.unpack(">8sIhHBB", d[o:o + 18])
        if raw[:4] == b"\0\0\0\0":
            so = struct.unpack(">I", raw[4:])[0]
            name = d[strtab + so:d.index(b"\0", strtab + so)].decode("latin-1")
        else:
            name = raw.rstrip(b"\0").decode("latin-1")
        aux = d[o + 18:o + 18 + 18 * naux]
        print("symbol %d %s value %08x section %d type %d class %d aux %s" %
              (i, name, value, scnum, typ, sclass, aux.hex()))
        i += 1 + naux


main(sys.argv[1])
