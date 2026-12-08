#!/usr/bin/env python3
"""Replace files in a copy of a NUON disc image.

The image is ISO 9660 with 2048-byte sectors (a .iso, or a .bin of a data
disc). Each FILE=PATH argument replaces the contents of the file at that
path on the disc (for example /NUON/nuon.run) with the file PATH, which must
fit in the sectors the original occupies; the directory record's size is
updated if it changed. Everything else is copied unchanged, so a rebuilt
program gives back the original image when it is identical.

usage: nuon-disc.py IMAGE -o OUT FILE=PATH...
"""
import argparse
import shutil
import struct
import sys

SECTOR = 2048


def find(img, path):
    """(offset of the directory record, extent, size) of a file."""
    img.seek(16 * SECTOR)
    pvd = img.read(SECTOR)
    if pvd[1:6] != b"CD001":
        raise SystemExit("not an ISO 9660 image with 2048-byte sectors")
    root = pvd[156:190]
    extent, size = struct.unpack("<I", root[2:6])[0], \
        struct.unpack("<I", root[10:14])[0]
    parts = [p for p in path.strip("/").split("/") if p]
    for i, part in enumerate(parts):
        img.seek(extent * SECTOR)
        data = img.read(size)
        off = 0
        found = None
        while off < len(data):
            n = data[off]
            if n == 0:
                off = (off // SECTOR + 1) * SECTOR
                continue
            rec = data[off:off + n]
            name = rec[33:33 + rec[32]].decode("latin-1").split(";")[0]
            if name.lower() == part.lower():
                found = (extent * SECTOR + off,
                         struct.unpack("<I", rec[2:6])[0],
                         struct.unpack("<I", rec[10:14])[0],
                         bool(rec[25] & 2))
                break
            off += n
        if found is None:
            raise SystemExit("%s: no %s" % (path, part))
        recoff, extent, size, is_dir = found
        if is_dir != (i < len(parts) - 1):
            raise SystemExit("%s: %s is %sa directory"
                             % (path, part, "" if is_dir else "not "))
    return recoff, extent, size


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("image")
    ap.add_argument("-o", dest="out", required=True)
    ap.add_argument("files", nargs="+", metavar="FILE=PATH")
    args = ap.parse_args()
    shutil.copyfile(args.image, args.out)
    with open(args.out, "r+b") as img:
        for spec in args.files:
            path, _, src = spec.partition("=")
            recoff, extent, size = find(img, path)
            with open(src, "rb") as f:
                new = f.read()
            room = (size + SECTOR - 1) // SECTOR * SECTOR
            if len(new) > room:
                sys.exit("%s: %d bytes do not fit in the %d of %s"
                         % (src, len(new), room, path))
            img.seek(extent * SECTOR)
            img.write(new)
            if len(new) < size:
                img.write(b"\0" * (room - len(new)))
            if len(new) != size:
                img.seek(recoff + 10)
                img.write(struct.pack("<I", len(new)) +
                          struct.pack(">I", len(new)))
            print("%s: %s (%d bytes)" % (path, src, len(new)))


if __name__ == "__main__":
    main()
