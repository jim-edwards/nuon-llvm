#!/usr/bin/env python3
"""Build, run and read back cctest, the compiler test program in bench/cctest.

cctest runs feature tests and benchmarks on a NUON (or in Nuance) and ends
by cycling through a summary screen and data pages: grids of black and
white cells that hold its results. This script reads those pages back from
screenshots or from frames of a video capture of a real NUON.

  nuon-cctest.py build  [--opt -O2] [--out DIR]
      Builds cctest-mgcc.cof (VM Labs mgcc and mg++) and cctest-clang.cof
      (nuon-llvm's clang), and NUON.CD images of both for CD-R.
  nuon-cctest.py run    [--opt -O2] [--out DIR] [--json FILE]
      Builds both, runs them in Nuance's headless runner, decodes their data
      pages and compares the results.
  nuon-cctest.py expect [--opt -O2] [--out DIR]
      Runs the mgcc build and writes its checksums to bench/cctest/expected.h
      (do this after changing a test).
  nuon-cctest.py decode IMAGE... [--json FILE]
      Reads results from screenshots or captured frames (PNG, BMP or PPM),
      for instance of a run on real hardware.

Needs $VMLABS (the SDK) for builds; --tools names nuon-llvm's bin directory
and --nuance-cli Nuance's headless runner (default: on $PATH).
"""
import argparse
import json
import os
import shutil
import struct
import subprocess
import sys
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "bench", "cctest")

# The data page grid, as main.c draws it on its 360x240 screen.
GRID_W, GRID_H = 81, 54
MAGIC = b"NCT"

FEATURES = None  # names, read from main.c
BENCHES = None


def read_names():
    """The feature and benchmark names, in order, from main.c."""
    import re
    text = open(os.path.join(SRC, "main.c")).read()
    feats = text[text.index("features[] = {"):text.index("#define NFEAT")]
    benches = text[text.index("benches[] = {"):text.index("#define NBENCH")]
    return (re.findall(r'\{"([^"]+)", t_', feats),
            re.findall(r'\{"([^"]+)", b_', benches))


# ---------------------------------------------------------------------------
# Images
# ---------------------------------------------------------------------------

def load_png(data):
    """Decodes a non-interlaced 8-bit PNG (grey, RGB or RGBA, or a palette)."""
    pos, chunks = 8, {}
    idat = b""
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IDAT":
            idat += body
        else:
            chunks[kind] = body
        pos += 12 + n
    w, h, depth, ctype, _, _, interlace = struct.unpack(">IIBBBBB",
                                                        chunks[b"IHDR"])
    if depth != 8 or interlace:
        raise ValueError("only 8-bit non-interlaced PNG files are read")
    bpp = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
    raw = zlib.decompress(idat)
    stride = w * bpp
    rows, prev = [], bytearray(stride)
    for y in range(h):
        f = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if f == 1:
                line[i] = (line[i] + a) & 255
            elif f == 2:
                line[i] = (line[i] + b) & 255
            elif f == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if pa <= pb and pa <= pc else b if pb <= pc else c
                line[i] = (line[i] + pr) & 255
        rows.append(line)
        prev = line
    pal = chunks.get(b"PLTE")
    luma = []
    for line in rows:
        out = []
        for x in range(w):
            if ctype == 3:
                r, g, b = pal[3 * line[x]:3 * line[x] + 3]
            elif bpp <= 2:
                r = g = b = line[x * bpp]
            else:
                r, g, b = line[x * bpp:x * bpp + 3]
            out.append((299 * r + 587 * g + 114 * b) // 1000)
        luma.append(out)
    return w, h, luma


def load_bmp(data):
    off, = struct.unpack("<I", data[10:14])
    w, h, _, bits = struct.unpack("<iiHH", data[18:30])
    if bits not in (24, 32):
        raise ValueError("only 24- and 32-bit BMP files are read")
    top_down = h < 0
    h = abs(h)
    stride = (w * bits // 8 + 3) & ~3
    luma = []
    for row in range(h):
        y = row if top_down else h - 1 - row
        base = off + y * stride
        line = []
        for x in range(w):
            b, g, r = data[base + x * bits // 8:base + x * bits // 8 + 3]
            line.append((299 * r + 587 * g + 114 * b) // 1000)
        luma.append(line)
    return w, h, luma


def load_ppm(data):
    parts, pos = [], 2
    while len(parts) < 3:
        while data[pos:pos + 1].isspace():
            pos += 1
        if data[pos:pos + 1] == b"#":
            pos = data.index(b"\n", pos)
            continue
        end = pos
        while not data[end:end + 1].isspace():
            end += 1
        parts.append(int(data[pos:end]))
        pos = end
    w, h, _ = parts
    pos += 1
    luma = []
    for y in range(h):
        line = []
        for x in range(w):
            r, g, b = data[pos:pos + 3]
            pos += 3
            line.append((299 * r + 587 * g + 114 * b) // 1000)
        luma.append(line)
    return w, h, luma


def load_image(path):
    data = open(path, "rb").read()
    if data[:8] == b"\x89PNG\r\n\x1a\n":
        return load_png(data)
    if data[:2] == b"BM":
        return load_bmp(data)
    if data[:2] == b"P6":
        return load_ppm(data)
    raise ValueError("%s: not a PNG, BMP or PPM file" % path)


# ---------------------------------------------------------------------------
# Data pages
# ---------------------------------------------------------------------------

def fit_line(points):
    """Least squares a + b*k through (k, position) points."""
    n = len(points)
    sk = sum(k for k, _ in points)
    sp = sum(p for _, p in points)
    skk = sum(k * k for k, _ in points)
    skp = sum(k * p for k, p in points)
    d = n * skk - sk * sk
    b = (n * skp - sk * sp) / d
    return (sp - b * sk) / n, b


def transitions(values, thresh):
    """Positions where a line of pixels changes between dark and light."""
    out, prev = [], values[0] > thresh
    for i in range(1, len(values)):
        cur = values[i] > thresh
        if cur != prev:
            out.append(i - 0.5)
            prev = cur
    return out


def decode_page(w, h, luma):
    """Returns the bytes of a data page in an image, or None."""
    flat = sorted(v for line in luma[::4] for v in line[::4])
    lo, hi = flat[len(flat) // 20], flat[-len(flat) // 20 - 1]
    if hi - lo < 64:
        return None
    thresh = (lo + hi) / 2
    # The grid is the box around the light pixels; the page is dark outside.
    cols = [sum(1 for y in range(0, h, 2) if luma[y][x] > thresh)
            for x in range(w)]
    rows = [sum(1 for x in range(0, w, 2) if luma[y][x] > thresh)
            for y in range(h)]
    need_c, need_r = h // 2 // 20, w // 2 // 20
    xs = [x for x in range(w) if cols[x] > need_c]
    ys = [y for y in range(h) if rows[y] > need_r]
    if not xs or not ys:
        return None
    left, right, top, bottom = xs[0], xs[-1] + 1, ys[0], ys[-1] + 1
    cw, ch = (right - left) / GRID_W, (bottom - top) / GRID_H
    if cw < 2 or ch < 2:
        return None
    # The clock row and column give each cell's boundaries; fit a line to
    # them, which allows for scaling and a shift.
    y0 = int(top + ch / 2)
    xt = transitions([luma[y0][x] for x in range(left, right)], thresh)
    x0 = int(left + cw / 2)
    yt = transitions([luma[y][x0] for y in range(top, bottom)], thresh)
    if len(xt) >= GRID_W // 2 and len(yt) >= GRID_H // 2:
        xa, xb = fit_line([(round(t / cw), left + t) for t in xt])
        ya, yb = fit_line([(round(t / ch), top + t) for t in yt])
    else:
        xa, xb, ya, yb = left, cw, top, ch

    def cell(c, r):
        cx, cy = xa + xb * (c + 0.5), ya + yb * (r + 0.5)
        total = n = 0
        for dy in (-0.2, 0, 0.2):
            for dx in (-0.2, 0, 0.2):
                x, y = int(cx + dx * xb), int(cy + dy * yb)
                if 0 <= x < w and 0 <= y < h:
                    total += luma[y][x]
                    n += 1
        return n and total / n > thresh

    # The clock row must alternate, starting light.
    if not all(cell(c, 0) == (c % 2 == 0) for c in range(GRID_W)):
        return None
    bits = [1 if cell(c, r) else 0
            for r in range(1, GRID_H - 1) for c in range(1, GRID_W - 1)]
    data = bytes(int("".join(map(str, bits[i:i + 8])), 2)
                 for i in range(0, len(bits) - 7, 8))
    if data[:3] != MAGIC:
        return None
    n = struct.unpack(">H", data[5:7])[0]
    body = data[:7 + n]
    crc, = struct.unpack(">I", data[7 + n:11 + n])
    if zlib.crc32(body) & 0xffffffff != crc:
        return None
    return data[3], data[4], data[7:7 + n]


def decode_images(paths):
    """Joins the data pages found in the images into a results record. The
    images are read in the order given until every page has been seen."""
    pages, total = {}, None
    for p in paths:
        if total is not None and len(pages) == total:
            break
        try:
            got = decode_page(*load_image(p))
        except (ValueError, IndexError, struct.error, zlib.error) as e:
            print("%s: %s" % (p, e), file=sys.stderr)
            continue
        if got:
            page, count, data = got
            pages[page] = data
            total = count
    if total is None or len(pages) < total:
        return None
    return parse_record(b"".join(pages[i] for i in range(total)))


def parse_record(rec):
    feats, benches = read_names()
    pos = 0

    def take(n):
        nonlocal pos
        pos += n
        return rec[pos - n:pos]

    version = take(1)[0]
    if version != 2:
        raise ValueError("record version %d, this script reads 2" % version)
    build = take(32).rstrip(b"\0").decode()
    alt = take(32).rstrip(b"\0").decode()
    nf, nb = take(2)
    if nf != len(feats) or nb != len(benches):
        raise ValueError("the record has %d features and %d benchmarks, "
                         "main.c %d and %d" % (nf, nb, len(feats),
                                               len(benches)))
    out = {"build": build, "other": alt, "features": [], "benchmarks": []}
    for i in range(nf):
        s, st = struct.unpack(">IB", take(5))
        out["features"].append({"name": feats[i], "checksum": "%08x" % s,
                                "status": st})
    for i in range(nb):
        s, st, us, units, ast, aus = struct.unpack(">IBIIBI", take(18))
        out["benchmarks"].append({
            "name": benches[i], "checksum": "%08x" % s, "status": st,
            "us": us, "units": units, "other_status": ast, "other_us": aus})
    return out


# ---------------------------------------------------------------------------
# Building and running
# ---------------------------------------------------------------------------

def build(args, which=("mgcc", "clang"), extra_opt=""):
    if not os.environ.get("VMLABS"):
        sys.exit("set VMLABS to the SDK's vmlabs directory")
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)
    tools = os.path.abspath(args.tools)
    opt = (args.opt + " " + extra_opt).strip()
    targets = list(which) + ["%s/cd-%s/NUON.CD" % (out, w) for w in which]
    r = subprocess.run(["make", "-C", SRC, "O=" + out, "OPT=" + opt,
                        "CLANG=" + os.path.join(tools, "clang")] + targets,
                       capture_output=True, text=True)
    if r.returncode:
        sys.exit("build failed:\n" + r.stdout + r.stderr)
    return {w: os.path.join(out, "cctest-%s.cof" % w) for w in which}


def run(args, cof):
    """Runs a build in Nuance until its data pages have been seen."""
    shots = cof + ".shots"
    shutil.rmtree(shots, ignore_errors=True)
    os.makedirs(shots)
    cmd = [args.nuance_cli, "--frames", str(args.frames), "--shot-every",
           "30", "--out", shots, "--report", os.path.join(shots, "report.json"),
           cof]
    subprocess.run(cmd, capture_output=True)
    # The pages show at the end of the run: look from the last screenshot
    # back.
    images = sorted((os.path.join(shots, f) for f in os.listdir(shots)
                     if f.endswith(".png")), reverse=True)
    res = decode_images(images)
    if not res:
        sys.exit("%s: no complete set of data pages in %d screenshots in %s"
                 % (cof, len(images), shots))
    return res


STATUS = {0: "FAIL", 1: "ok", 2: "??", 3: "-"}


def report(results):
    """Prints the builds side by side; returns the number of problems."""
    names = list(results)
    problems = 0
    first = results[names[0]]
    print("%-12s" % "feature" + "".join("%-22s" % n for n in names))
    for i, f in enumerate(first["features"]):
        cells, sums = [], set()
        for n in names:
            g = results[n]["features"][i]
            sums.add(g["checksum"])
            cells.append("%s %-4s" % (g["checksum"], STATUS[g["status"]]))
            problems += g["status"] == 0
        flag = "" if len(sums) == 1 else "  <-- builds differ"
        problems += len(sums) != 1
        print("%-12s" % f["name"] + "".join("%-22s" % c for c in cells) + flag)
    print()
    print("%-12s" % "benchmark" + "".join(
        "%-30s" % ("%s (other)" % results[n]["build"]) for n in names))
    totals = {n: [0, 0] for n in names}
    for i, b in enumerate(first["benchmarks"]):
        cells, sums = [], set()
        for n in names:
            g = results[n]["benchmarks"][i]
            sums.add(g["checksum"])
            other = ("%9.1f" % (g["other_us"] / 1000)
                     if g["other_status"] != 3 else "        -")
            cells.append("%9.1f ms %s %-4s" % (g["us"] / 1000, other,
                                               STATUS[g["status"]]))
            problems += g["status"] == 0 or g["other_status"] == 0
            if g["other_status"] != 3:
                totals[n][0] += g["us"]
                totals[n][1] += g["other_us"]
        problems += len(sums) != 1
        print("%-12s" % b["name"] + "".join("%-30s" % c for c in cells) +
              ("" if len(sums) == 1 else "  <-- builds differ"))
    print()
    for n in names:
        own, other = totals[n]
        if own:
            print("%s: C benchmarks %.1f ms, the other compiler's copies "
                  "%.1f ms (%.0f%%)" % (results[n]["build"], own / 1000,
                                       other / 1000, 100.0 * other / own))
    return problems


def write_expected(res):
    lines = ["/*",
             " * cctest: what a build with the VM Labs compiler computed, as",
             " * utils/nuon-cctest.py expect wrote it (%s)." % res["build"],
             " */", "#define HAVE_EXPECTED 1",
             "static const u32 expect_feat[] = {"]
    for f in res["features"]:
        lines.append("    0x%s, /* %s */" % (f["checksum"], f["name"]))
    lines += ["};", "static const u32 expect_bench[] = {"]
    for b in res["benchmarks"]:
        lines.append("    0x%s, /* %s */" % (b["checksum"], b["name"]))
    lines += ["};", "#define EXPECT_FEAT(i) expect_feat[i]",
              "#define EXPECT_BENCH(i) expect_bench[i]", ""]
    with open(os.path.join(SRC, "expected.h"), "w") as f:
        f.write("\n".join(lines))


def main():
    ap = argparse.ArgumentParser(
        description=__doc__.split("\n")[0],
        formatter_class=argparse.RawDescriptionHelpFormatter, epilog=__doc__)
    ap.add_argument("command", choices=["build", "run", "expect", "decode"])
    ap.add_argument("images", nargs="*")
    ap.add_argument("--opt", default="-O2")
    ap.add_argument("--out", default="cctest-build")
    ap.add_argument("--tools", default=os.path.join(ROOT, "build", "bin"),
                    help="nuon-llvm's bin directory (clang, nuon-*)")
    ap.add_argument("--nuance-cli", default="nuance-cli")
    ap.add_argument("--frames", type=int, default=3600,
                    help="how long to run each build in Nuance")
    ap.add_argument("--json", help="also write the results there")
    args = ap.parse_args()

    if args.command == "decode":
        res = decode_images(args.images)
        if not res:
            sys.exit("no complete set of data pages in those images")
        results = {res["build"]: res}
    elif args.command == "build":
        for w, cof in build(args).items():
            print("%s: %s" % (w, cof))
        return 0
    elif args.command == "expect":
        cof = build(args, ("mgcc",))["mgcc"]
        res = run(args, cof)
        write_expected(res)
        print("wrote %s from %s" % (os.path.join(SRC, "expected.h"),
                                    res["build"]))
        return 0
    else:
        cofs = build(args)
        results = {}
        for w, cof in cofs.items():
            res = run(args, cof)
            results[res["build"]] = res
    if args.json:
        with open(args.json, "w") as f:
            json.dump(results, f, indent=1)
    return 1 if report(results) else 0


if __name__ == "__main__":
    sys.exit(main())
