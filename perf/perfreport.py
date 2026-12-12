"""The wiki page of the performance tests: Performance.md and its charts.

nuon-perf.py report RESULTS.json --wiki DIR [--history perf/results]
writes DIR/Performance.md and DIR/images/perf/*.svg. The charts are plain
SVG with their own light and dark colours; every value they show is also in
a table on the page.

Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
Exceptions. See the LICENSE file for license information.
SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""
import datetime
import glob
import html
import json
import math
import os
import re

LEVELS = ["O0", "O1", "O2", "O3", "Os"]
FONT = 'system-ui,-apple-system,&quot;Segoe UI&quot;,sans-serif'

# The reference palette of the charts (light, dark).
SERIES = [("#2a78d6", "#3987e5"), ("#eb6834", "#d95926"),
          ("#1baf7a", "#199e70"), ("#eda100", "#c98500"),
          ("#e87ba4", "#d55181")]
# Diverging: red below 1x (the SDK's code is better), blue above.
DIVERGE_LIGHT = ["#c23535", "#e0807d", "#f1bdb9", "#f0efec", "#b7d3f6",
                 "#6da7ec", "#2a78d6", "#184f95"]
DIVERGE_DARK = ["#e66767", "#b05250", "#6e3c3b", "#383835", "#1c3d63",
                "#256abf", "#3987e5", "#86b6ef"]
BINS = [0.8, 0.9, 0.97, 1.03, 1.1, 1.25, 1.5]  # bin edges between colours


def style(extra=""):
    """The colour roles, light and dark."""
    light = {"surface": "#fcfcfb", "ink": "#0b0b0b", "ink2": "#52514e",
             "muted": "#898781", "grid": "#e1e0d9", "axis": "#c3c2b7"}
    dark = {"surface": "#1a1a19", "ink": "#f0efec", "ink2": "#c3c2b7",
            "muted": "#898781", "grid": "#2c2c2a", "axis": "#383835"}
    for i, (l, d) in enumerate(SERIES):
        light["s%d" % (i + 1)] = l
        dark["s%d" % (i + 1)] = d
    for i, (l, d) in enumerate(zip(DIVERGE_LIGHT, DIVERGE_DARK)):
        light["d%d" % i] = l
        dark["d%d" % i] = d
    # Ink inside a diverging cell: dark on the light steps, light on the
    # strong ones.
    light["dink-dark"], dark["dink-dark"] = "#0b0b0b", "#f0efec"
    light["dink-light"], dark["dink-light"] = "#ffffff", "#0b0b0b"

    def rules(v):
        out = []
        for k in v:
            if k[0] in "sd" and k[1:].isdigit():
                out.append(".f-%s{fill:%s}.k-%s{stroke:%s}" % (k, v[k], k, v[k]))
        out.append(".bg{fill:%s}" % v["surface"])
        out.append(".ink{fill:%s}.ink2{fill:%s}.muted{fill:%s}" % (
            v["ink"], v["ink2"], v["muted"]))
        out.append(".grid{stroke:%s}.axis{stroke:%s}" % (v["grid"], v["axis"]))
        out.append(".gap{stroke:%s}" % v["surface"])
        out.append(".dk{fill:%s}.dl{fill:%s}" % (v["dink-dark"],
                                                 v["dink-light"]))
        return "".join(out)
    return ("<style>text{font-family:%s}%s"
            "@media (prefers-color-scheme:dark){%s}%s</style>" % (
                FONT, rules(light), rules(dark), extra))


def svg(w, h, body, title):
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" '
            'viewBox="0 0 %d %d" role="img"><title>%s</title>%s'
            '<rect class="bg" x="0" y="0" width="%d" height="%d" rx="8"/>%s'
            '</svg>\n' % (w, h, w, h, html.escape(title), style(), w, h, body))


def text(x, y, s, cls="ink", size=12, anchor="start", weight="normal"):
    return ('<text x="%.1f" y="%.1f" class="%s" font-size="%d" '
            'text-anchor="%s" font-weight="%s">%s</text>' % (
                x, y, cls, size, anchor, weight, html.escape(s)))


def bar_path(x0, y0, x1, y1, horizontal, radius=4):
    """A bar from (x0, y0) at the baseline to (x1, y1), its data end
    rounded."""
    if horizontal:
        left, right = min(x0, x1), max(x0, x1)
        top, bottom = y0, y1
        r = min(radius, (right - left) / 2, (bottom - top) / 2)
        if x1 >= x0:  # rounded right end
            return ("M%.1f,%.1fH%.1fQ%.1f,%.1f %.1f,%.1fV%.1fQ%.1f,%.1f "
                    "%.1f,%.1fH%.1fZ" % (left, top, right - r, right, top,
                                         right, top + r, bottom - r, right,
                                         bottom, right - r, bottom, left))
        return ("M%.1f,%.1fH%.1fQ%.1f,%.1f %.1f,%.1fV%.1fQ%.1f,%.1f "
                "%.1f,%.1fH%.1fZ" % (right, top, left + r, left, top, left,
                                     top + r, bottom - r, left, bottom,
                                     left + r, bottom, right))
    left, right = x0, x1
    top, bottom = min(y0, y1), max(y0, y1)
    r = min(radius, (right - left) / 2, (bottom - top) / 2)
    if y1 <= y0:  # rounded top
        return ("M%.1f,%.1fV%.1fQ%.1f,%.1f %.1f,%.1fH%.1fQ%.1f,%.1f %.1f,"
                "%.1fV%.1fZ" % (left, bottom, top + r, left, top, left + r,
                                top, right - r, right, top, right, top + r,
                                bottom))
    return ("M%.1f,%.1fV%.1fQ%.1f,%.1f %.1f,%.1fH%.1fQ%.1f,%.1f %.1f,%.1f"
            "V%.1fZ" % (left, top, bottom - r, left, bottom, left + r, bottom,
                        right - r, right, bottom, right, bottom - r, top))


# ---------------------------------------------------------------------------
# Numbers
# ---------------------------------------------------------------------------

def geomean(xs):
    xs = [x for x in xs if x and x > 0]
    return math.exp(sum(math.log(x) for x in xs) / len(xs)) if xs else None


def index(data, games=False):
    """The results that passed, of the tests (or of the games)."""
    return {(r["test"], r["compiler"], r["level"]): r
            for r in data["results"]
            if "error" not in r and r.get("ok")
            and bool(r.get("game")) == games}


def ratios(data, base="sdk", other="clang", games=False, phase="warm"):
    """{level: {test: (speed, size)}} for the tests (or games) both builds
    passed."""
    idx = index(data, games)
    tests = sorted({r["test"] for r in data["results"]
                    if bool(r.get("game")) == games})
    out = {}
    for level in data["meta"]["levels"]:
        row = {}
        for t in tests:
            a, b = idx.get((t, base, level)), idx.get((t, other, level))
            if a and b:
                row[t] = ((a[phase]["cycles"] / b[phase]["cycles"])
                          if phase in b else None,
                          a["size"]["code"] / b["size"]["code"])
        out[level] = row
    return out


def summary(data, other="clang"):
    r = ratios(data, other=other)
    return {l: (geomean([v[0] for v in r[l].values()]),
                geomean([v[1] for v in r[l].values()])) for l in r}


# ---------------------------------------------------------------------------
# Charts
# ---------------------------------------------------------------------------

def chart_levels(summ, local=None, names=None,
                 title="nuon-llvm clang over the SDK's mgcc, by level",
                 subtitle="geometric mean over the tests; above 1x clang's "
                 "code is faster (warm cycles) or smaller (code bytes)"):
    """Speed and code size over the SDK's, per level: bars from 1x, and
    the size of -mlocal code when there is one (or the series in names)."""
    names = list(names or ["speed", "code size"])
    if local:
        summ = {l: summ[l] + ((local[l][1] if l in local else None),)
                for l in summ}
        names.append("code size, -mlocal")
    w, h = 720, 360
    left, right, top, bottom = 70, 24, 96, 50
    vals = [v for l in LEVELS if l in summ for v in summ[l] if v]
    lo = min(0.8, math.floor(min(vals) * 10) / 10)
    hi = max(1.2, math.ceil(max(vals) * 10) / 10 + 0.05)
    ph = h - top - bottom
    y = lambda v: top + ph * (hi - v) / (hi - lo)
    body = [text(24, 30, title, size=15, weight="600"),
            text(24, 50, subtitle, "ink2", 12)]
    # Legend, on a row of its own under the title.
    lx = 24
    for i, name in enumerate(names):
        body.append('<rect class="f-s%d" x="%d" y="64" width="12" height="12" '
                    'rx="2"/>' % (i + 1, lx))
        body.append(text(lx + 18, 74, name, "ink2", 12))
        lx += 40 + 7 * len(name)
    # Grid and axis.
    v = math.ceil(lo * 10) / 10
    while v <= hi + 1e-9:
        cls = "axis" if abs(v - 1) < 1e-9 else "grid"
        body.append('<line class="%s" x1="%d" x2="%d" y1="%.1f" y2="%.1f" '
                    'stroke-width="1"/>' % (cls, left, w - right, y(v), y(v)))
        body.append(text(left - 8, y(v) + 4, "%.1f×" % v, "muted", 11, "end"))
        v = round(v + 0.1, 2)
    band = (w - left - right) / len(LEVELS)
    bw = min(24, band / 4)
    for i, level in enumerate(LEVELS):
        if level not in summ:
            continue
        cx = left + band * (i + 0.5)
        n = len(summ[level])
        for j, value in enumerate(summ[level]):
            if not value:
                continue
            x0 = cx + (j - n / 2) * (bw + 2)
            body.append('<path class="f-s%d" d="%s"/>' % (
                j + 1, bar_path(x0, y(1), x0 + bw, y(value), False)))
            ty = y(value) - 6 if value >= 1 else y(value) + 14
            body.append(text(x0 + bw / 2, ty, "%.2f" % value, "ink", 11,
                             "middle"))
        body.append(text(cx, h - bottom + 22, "-" + level, "ink2", 12,
                         "middle"))
    return svg(w, h, "".join(body), title)


def cell_class(v):
    for i, edge in enumerate(BINS):
        if v < edge:
            return i
    return len(BINS)


def chart_heat(r, which, title):
    """Tests by levels, each cell coloured by the ratio and labelled."""
    tests = sorted({t for l in r for t in r[l]})
    cw, ch = 74, 24
    left, top = 110, 100
    w = left + cw * len(LEVELS) + 24
    h = top + ch * len(tests) + 70
    body = [text(24, 30, title, size=15, weight="600"),
            text(24, 50, "the SDK's warm cycles over clang's" if which == 0
                 else "the SDK's code bytes over clang's",
                 "ink2", 12) ,
            text(24, 66, "blue: clang better; red: the SDK's better", "ink2",
                 12)]
    for j, level in enumerate(LEVELS):
        body.append(text(left + cw * (j + 0.5), top - 8, "-" + level,
                         "ink2", 12, "middle"))
    for i, t in enumerate(tests):
        yy = top + ch * i
        body.append(text(left - 10, yy + 16, t, "ink2", 12, "end"))
        for j, level in enumerate(LEVELS):
            v = r.get(level, {}).get(t)
            x = left + cw * j
            if not v:
                body.append(text(x + cw / 2, yy + 16, "-", "muted", 11,
                                 "middle"))
                continue
            k = cell_class(v[which])
            body.append('<rect class="f-d%d" x="%.1f" y="%.1f" width="%d" '
                        'height="%d" rx="3"/>' % (k, x + 1, yy + 1, cw - 2,
                                                   ch - 2))
            ink = "dl" if k in (0, 6, 7) else "dk"
            body.append(text(x + cw / 2, yy + 16, "%.2f" % v[which], ink, 11,
                             "middle"))
    # Key.
    ky = top + ch * len(tests) + 22
    edges = ["<0.8", "0.8", "0.9", "0.97", "1.03", "1.1", "1.25", "≥1.5"]
    kw = (w - 48) / 8
    for k in range(8):
        body.append('<rect class="f-d%d" x="%.1f" y="%d" width="%.1f" '
                    'height="12" rx="2"/>' % (k, 24 + k * kw, ky, kw - 2))
        body.append(text(24 + k * kw, ky + 28, edges[k], "muted", 10))
    return svg(w, h, "".join(body), title)


def chart_history(history, which, title):
    """The geometric means over the commits, one line per level."""
    w, h = 720, 360
    left, right, top, bottom = 70, 90, 96, 56
    pts = [(e, summ) for e, summ in history]
    vals = [s[l][which] for _, s in pts for l in LEVELS
            if l in s and s[l][which]]
    lo = min(0.5, math.floor(min(vals) * 10) / 10)
    hi = math.ceil(max(vals) * 10) / 10 + 0.05
    pw, ph = w - left - right, h - top - bottom
    n = len(pts)
    x = lambda i: left + (pw * i / (n - 1) if n > 1 else pw / 2)
    y = lambda v: top + ph * (hi - v) / (hi - lo)
    body = [text(24, 30, title, size=15, weight="600"),
            text(24, 50, "geometric mean over the tests, the SDK's mgcc = 1x, "
                 "at each step of the work", "ink2", 12)]
    v = math.ceil(lo * 10) / 10
    step = 0.1 if hi - lo < 1.2 else 0.2
    while v <= hi + 1e-9:
        cls = "axis" if abs(v - 1) < 1e-9 else "grid"
        body.append('<line class="%s" x1="%d" x2="%d" y1="%.1f" y2="%.1f"/>' % (
            cls, left, left + pw, y(v), y(v)))
        body.append(text(left - 8, y(v) + 4, "%.1f×" % v, "muted", 11, "end"))
        v = round(v + step, 2)
    for i, (e, _) in enumerate(pts):
        body.append(text(x(i), h - bottom + 18, str(i), "muted", 11,
                         "middle"))
    body.append(text(left + pw / 2, h - bottom + 36, "step (see the table)",
                     "muted", 11, "middle"))
    # Legend (five series: a legend, and labels at the line ends).
    for k, level in enumerate(LEVELS):
        body.append('<rect class="f-s%d" x="%d" y="68" width="12" '
                    'height="3" rx="1"/>' % (k + 1, 24 + k * 62))
        body.append(text(24 + k * 62 + 16, 73, "-" + level, "ink2", 11))
    ends = []
    for k, level in enumerate(LEVELS):
        coords = [(x(i), y(s[level][which])) for i, (_, s) in enumerate(pts)
                  if level in s and s[level][which]]
        if not coords:
            continue
        d = "M" + " L".join("%.1f,%.1f" % c for c in coords)
        body.append('<path class="k-s%d" d="%s" fill="none" stroke-width="2" '
                    'stroke-linejoin="round" stroke-linecap="round"/>' % (
                        k + 1, d))
        for cx, cy in coords:
            body.append('<circle class="f-s%d gap" cx="%.1f" cy="%.1f" r="4" '
                        'stroke-width="2"/>' % (k + 1, cx, cy))
        ends.append([coords[-1][1], level, pts[-1][1][level][which]])
    # End labels, nudged apart.
    ends.sort()
    for i in range(1, len(ends)):
        if ends[i][0] - ends[i - 1][0] < 14:
            ends[i][0] = ends[i - 1][0] + 14
    for ey, level, value in ends:
        body.append(text(left + pw + 8, ey + 4, "-%s %.2f" % (level, value),
                         "ink2", 11))
    return svg(w, h, "".join(body), title)


def chart_cycles(data, levels=("O2", "Os"), games=False,
                 title="Where the cycles go",
                 subtitle="warm runs of all the tests both compilers pass, "
                 "in millions of cycles"):
    """Where the warm runs' cycles go, summed over the tests (or games):
    packets issued, dead cycles of taken nop-form branches, cache
    misses."""
    data = dict(data, results=[r for r in data["results"]
                               if r["compiler"] in ("sdk", "clang")
                               and bool(r.get("game")) == games
                               and not r.get("size_only")])
    idx = index(data, games)
    tests = sorted({r["test"] for r in data["results"]})
    rows = []
    for level in levels:
        for comp in ("sdk", "clang"):
            if not all((t, c, level) in idx for t in tests
                       for c in ("sdk", "clang")):
                ok = [t for t in tests if (t, "sdk", level) in idx
                      and (t, "clang", level) in idx]
            else:
                ok = tests
            tot = {"packets": 0, "dead_cycles": 0, "icache_stall": 0,
                   "dcache_stall": 0}
            for t in ok:
                wr = idx[(t, comp, level)]["warm"]
                for k in tot:
                    tot[k] += wr[k]
            rows.append(("%s -%s" % ("SDK mgcc" if comp == "sdk" else "clang",
                                     level), tot))
    parts = [("packets issued", "packets"), ("dead branch cycles",
                                             "dead_cycles"),
             ("instruction cache", "icache_stall"),
             ("data cache", "dcache_stall")]
    w = 720
    left, right, top = 120, 24, 96
    bh, gapy = 24, 18
    h = top + len(rows) * (bh + gapy) + 30
    mx = max(sum(t.values()) for _, t in rows)
    pw = w - left - right - 60
    body = [text(24, 30, title, size=15, weight="600"),
            text(24, 50, subtitle, "ink2", 12)]
    lx = 24
    for k, (name, _) in enumerate(parts):
        body.append('<rect class="f-s%d" x="%d" y="64" width="12" height="12" '
                    'rx="2"/>' % (k + 1, lx))
        body.append(text(lx + 18, 74, name, "ink2", 12))
        lx += 18 + 8 * len(name) + 24
    for i, (name, tot) in enumerate(rows):
        yy = top + i * (bh + gapy)
        body.append(text(left - 10, yy + 16, name, "ink2", 12, "end"))
        xx = left
        segs = [(k, tot[key]) for k, (_, key) in enumerate(parts) if tot[key]]
        for n, (k, v) in enumerate(segs):
            seg = pw * v / mx
            last = n == len(segs) - 1
            if last:
                body.append('<path class="f-s%d" d="%s"/>' % (
                    k + 1, bar_path(xx, yy, xx + seg, yy + bh, True)))
            else:
                body.append('<rect class="f-s%d" x="%.1f" y="%d" width="%.1f" '
                            'height="%d"/>' % (k + 1, xx, yy,
                                               max(seg - 2, 0.5), bh))
            xx += seg
        body.append(text(xx + 6, yy + 16, "%.2f" % (sum(tot.values()) / 1e6),
                         "ink", 12))
    return svg(w, h, "".join(body), title), rows, parts


def diagram():
    """How a test is measured."""
    w, h = 720, 230
    boxes = [(24, "perf/tests/*.c", "27 C programs,", "checksums from the host"),
             (196, "build", "SDK mgcc (Wine)", "and clang, -O0..-Os"),
             (368, "nuance-cli --perf", "cycle model:", "packets, branches, caches"),
             (540, "check and count", "checksums, cycles,", "code bytes")]
    body = [text(24, 30, "How a test is measured", size=15, weight="600")]
    for i, (x, a, b, c) in enumerate(boxes):
        body.append('<rect class="f-d3" x="%d" y="60" width="156" height="90" '
                    'rx="8"/>' % x)
        body.append(text(x + 78, 88, a, "ink", 13, "middle", "600"))
        body.append(text(x + 78, 110, b, "ink2", 12, "middle"))
        body.append(text(x + 78, 128, c, "ink2", 12, "middle"))
        if i:
            body.append('<path class="k-s1" d="M%d,105 L%d,105" stroke-width="2"'
                        ' fill="none"/><path class="f-s1" d="M%d,100 L%d,105 '
                        'L%d,110 Z"/>' % (x - 14, x - 4, x - 8, x - 2, x - 8))
    body.append(text(24, 186, "Each program runs its timed part twice (caches "
                     "cold, then warm) between two marks the runner watches;",
                     "ink2", 12))
    body.append(text(24, 204, "both runs must return the host's checksum. "
                     "Speed is the warm run's cycles, size the test object's "
                     "code bytes.", "ink2", 12))
    return svg(w, h, "".join(body), "How a test is measured")


# ---------------------------------------------------------------------------
# The page
# ---------------------------------------------------------------------------

def load_history(path):
    """(label, summary) of each saved run, oldest first."""
    runs = []
    for f in sorted(glob.glob(os.path.join(path, "*.json"))):
        d = json.load(open(f))
        runs.append((d["meta"].get("step", 0), d["meta"], summary(d)))
    runs.sort(key=lambda r: r[0])
    return [(m, s) for _, m, s in runs]


def fmt(v):
    return "%.2f" % v if v else "-"


def main(args):
    data = json.load(open(args.results))
    meta = data["meta"]
    summ = summary(data)
    r = ratios(data)
    if not args.wiki:
        for level in LEVELS:
            if level in summ:
                print("-%s speed %.2fx size %.2fx" % (level, *summ[level]))
        return 0
    img = os.path.join(args.wiki, "images", "perf")
    os.makedirs(img, exist_ok=True)

    def write(name, content):
        with open(os.path.join(img, name), "w") as f:
            f.write(content)
    local = (summary(data, "clang-local")
             if "clang-local" in meta["compilers"] else None)
    write("levels.svg", chart_levels(summ, local))
    write("speed.svg", chart_heat(r, 0, "Speed, test by test"))
    write("size.svg", chart_heat(r, 1, "Code size, test by test"))
    cyc, rows, parts = chart_cycles(data)
    write("cycles.svg", cyc)
    write("measure.svg", diagram())
    allgames = sorted({x["test"] for x in data["results"] if x.get("game")})
    games = [g for g in allgames if any(
        "warm" in x for x in data["results"] if x["test"] == g)]
    size_games = [g for g in allgames if g not in games]
    gidx = index(data, games=True)
    for g in games:
        frames = ratios(data, games=True)
        start = ratios(data, games=True, phase="cold")
        gs = {l: (frames[l][g][0], start[l][g][0], frames[l][g][1])
              for l in LEVELS if l in frames and g in frames[l]}
        write("game-%s.svg" % g, chart_levels(
            gs, names=["frames", "start-up", "code size"],
            title="%s: nuon-llvm clang over the SDK's mgcc" % g.capitalize(),
            subtitle="above 1x clang's build runs faster (cycles, the mean "
            "over the link orders) or its code is smaller"))
    if games:
        gcyc, grows, gparts = chart_cycles(
            data, games=True, title="%s: where the cycles go"
            % ", ".join(g.capitalize() for g in games), subtitle="the frames after the first, the mean "
            "over the link orders, in millions of cycles")
        write("game-cycles.svg", gcyc)
    history = load_history(args.history) if args.history else []
    if len(history) > 1:
        write("history-speed.svg",
              chart_history(history, 0, "Speed over the work"))
        write("history-size.svg",
              chart_history(history, 1, "Code size over the work"))

    idx = index(data)
    tests = sorted({x["test"] for x in data["results"]})
    L = []
    a = L.append
    a("# Compiler performance\n")
    a("How the code of nuon-llvm's clang compares with that of the VM Labs "
      "compiler in the last SDK, at each optimisation level: its speed in "
      "cycles of the NUON's MPE 3, and its size in bytes. The tests and the "
      "tools that run them are in the repository's "
      "[`perf/`](https://github.com/jim-edwards/nuon-llvm/tree/main/perf) "
      "directory; this page is generated from their results "
      "(`perf/nuon-perf.py report`).\n")
    a("Results of %s, nuon-llvm `%s`.\n" % (meta["date"][:10],
                                            meta.get("nuon_llvm")))
    a("![clang over the SDK's mgcc, speed and code size by level]"
      "(images/perf/levels.svg)\n")
    a("| Level | Speed over the SDK | Code size over the SDK |")
    a("| --- | --- | --- |")
    for level in LEVELS:
        if level in summ:
            a("| -%s | %.2f× | %.2f× |" % (level, *summ[level]))
    a("")
    a("Above 1×, clang's code is faster (the SDK's warm cycles over clang's) "
      "or smaller (the SDK's code bytes over clang's). Each figure is the "
      "geometric mean over the tests that both compilers build and run "
      "correctly at that level.\n")
    if local:
        a("### Code for local memory\n")
        a("Code that runs from an MPE's local instruction memory (MPEs 1 and "
          "2, which have no cache, or overlays on MPEs 0 and 3) needs no "
          "padding to keep packets off cache lines: `clang -mlocal` leaves "
          "it out, and calls within a file take the short `jsr`. The SDK's "
          "compiler always places code for the cache. Its size over clang's "
          "with `-mlocal`, by level (the same tests, built and checked the "
          "same way):\n")
        a("| Level | Code size over the SDK, `-mlocal` |")
        a("| --- | --- |")
        for level in LEVELS:
            if level in local and local[level][1]:
                a("| -%s | %.2f× |" % (level, local[level][1]))
        a("")

    if games:
        a("## Games\n")
        a("Real programs, built from source that the NUON homebrew "
          "collection has, with a harness of ours in place of their "
          "platform code (`perf/games`): the same build by each compiler at "
          "each level, a fixed workload, checksums that every build must "
          "match.\n")
        about = meta.get("games", {})
        for g in games:
            a("### %s\n" % g.capitalize())
            if g in about:
                a("%s.\n" % about[g])
            a("![%s by level](images/perf/game-%s.svg)\n" % (g, g))
            a("| Level | SDK frames | clang frames | Frames | Start-up | "
              "SDK bytes | clang bytes | Size | Frames, link orders |")
            a("| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |")
            for level in LEVELS:
                sd, cl = gidx.get((g, "sdk", level)), gidx.get((g, "clang", level))
                if not sd or not cl:
                    continue
                spread = [x["warm"]["cycles"] / y["warm"]["cycles"]
                          for x, y in zip(sd.get("layouts", []),
                                          cl.get("layouts", []))]
                a("| -%s | %.1fM | %.1fM | %.2f× | %.2f× | %d | %d | %.2f× | %s |"
                  % (level, sd["warm"]["cycles"] / 1e6,
                     cl["warm"]["cycles"] / 1e6,
                     sd["warm"]["cycles"] / cl["warm"]["cycles"],
                     sd["cold"]["cycles"] / cl["cold"]["cycles"],
                     sd["size"]["code"], cl["size"]["code"],
                     sd["size"]["code"] / cl["size"]["code"],
                     "%.2f–%.2f" % (min(spread), max(spread))
                     if spread else ""))
            a("")
        if "doom" in games:
            a("clang's Doom is faster at every level. Its code is smaller "
              "at every level but `-O2`, where it is 1% larger and GCC "
              "2.95's own code is smaller than at its `-O1`. Inlining weighs the copies it makes (a function "
              "called from several places is inlined outside a busy loop "
              "only when it is small for the number of copies), which took "
              "Doom's code down 5 to 9% at `-O1` to `-O3` without changing "
              "its time. With `-mcache-line=64`, for programs that keep the "
              "BIOS's 64-byte instruction cache lines, Doom's code is about "
              "4% smaller still. Fuller delay slots took a quarter off the "
              "cycles Doom's taken branches leave empty at `-O1`, `-O2` and "
              "`-Os`; its frame times moved by less than where its code "
              "lands moves them. Pads that fit their packets (before, pads "
              "for a cache line piled up into runs no packet may hold), "
              "packets split where that saves pads, and 16-bit products "
              "took 3 to 4% off Doom's code and 3 to 10% off its frames, and "
              "3 to 11% off the other games' code.\n")
        a("A game's code is far larger than MPE 3's 4 KB direct-mapped "
          "instruction cache, so where each function lands matters: the same "
          "build runs up to a tenth faster or slower when its objects are "
          "linked in another order. Each build is linked in the makefile's "
          "order and in fixed shuffles of it, %d orders in all, and its "
          "time is the mean (the last column has the range of the orders' "
          "ratios, the SDK's link order against clang's same order). A "
          "ratio of the means is good to about 3%%: a change of a few bytes "
          "in cold code moves everything after it, and with it the mean, "
          "by as much as that even over 64 orders.\n"
          % max(len(r.get("layouts", [])) for r in data["results"]
                if r["test"] in games))
        a("![Where the cycles go, Doom](images/perf/game-cycles.svg)\n")
        a("Most of a frame waits for the caches, the same for both "
          "compilers: the game walks far more data and code than the "
          "caches hold. clang issues fewer packets.\n")
    if size_games:
        a("### Code size of other games\n")
        a("2D games, whose frames go to waiting for the display and to the "
          "SDK's libraries, which both builds share: the code their C "
          "compiles to, the SDK's bytes over clang's (above 1×, clang's is "
          "smaller).\n")
        a("| Game | " + " | ".join("-" + l for l in LEVELS) + " |")
        a("| --- |" + " ---: |" * len(LEVELS))
        about = meta.get("games", {})
        for g in size_games:
            cells = []
            for level in LEVELS:
                sd = gidx.get((g, "sdk", level))
                cl = gidx.get((g, "clang", level))
                if sd and cl:
                    cells.append("%.2f×" % (sd["size"]["code"] /
                                            cl["size"]["code"]))
                elif cl and any(x["test"] == g and x["compiler"] == "sdk" and
                                x["level"] == level and "error" in x
                                for x in data["results"]):
                    cells.append("SDK fails")
                else:
                    cells.append("-")
            name = about.get(g, g).split(":")[0]
            a("| %s | %s |" % (name, " | ".join(cells)))
        a("")
        if any("SDK fails" in line for line in L[-len(size_games) - 1:]):
            a("SDK fails: the SDK's assembler rejects packets it formed "
              "itself (`mgcc -Os -mreopt`; see \"Bugs in the original SDK\" "
              "in the repository's README).\n")

    a("## How it is measured\n")
    a("![How a test is measured](images/perf/measure.svg)\n")
    a("- **The tests.** 27 small C programs of the kinds games and media "
      "code run: integer mixes, sorting, lists, strings, block copies, a "
      "bytecode interpreter, hashing, bit twiddling, recursion, 64-bit maths, "
      "division, pixel work, a bit stream reader, ADPCM, an IDCT, "
      "rasterising, particles, a tokenizer, structures by value, CORDIC, "
      "software floating point, and a game-like frame whose code is about "
      "the size of MPE 3's instruction cache. Each has a set-up and a timed "
      "part that returns a checksum of everything it computed.")
    a("- **The compilers.** %s. The SDK's compiler is mgcc (GCC 2.95.3) "
      "from SDK release 2, the last VM Labs published (cc1 of 13 August "
      "2001, llama of 20 September 2001), run with Wine, with `-mreopt`, "
      "which has the assembler pack instructions into packets as the SDK's "
      "sample makefiles do. clang is nuon-llvm's (`%s`)." % (
          ", ".join(meta["compilers"].values()),
          # Not the source path the version names.
          re.sub(r" \(.*\)$", "", meta.get("clang", ""))))
    a("- **Correctness.** Both runs of each program must return the "
      "checksum the same program computes on the host (for the "
      "floating-point test, the SDK's `-O0` build's: its software floating "
      "point truncates where the host rounds). A result that is wrong does "
      "not count. Random programs check the compiler further "
      "(`perf/nuon-fuzz.py`).")
    a("- **Speed** is the cycles of the second, warm run in Nuance's cycle "
      "model (`nuance-cli --perf`): a cycle per packet; two dead cycles for "
      "each taken branch, call or return of the `nop` form; and the caches "
      "as the player's BIOS sets them up for MPE 3 (a 4 KB direct-mapped "
      "instruction cache of 64-byte blocks, a 3 KB three-way data cache of "
      "32-byte blocks searched a way per cycle from the last hit), with "
      "misses filled from the System Bus at about 74 cycles a block, as "
      "timed on a Samsung N501. It is a model: DMA and other MPEs do not "
      "compete for the bus.")
    a("- **Size** is the bytes of code in the test's object file (its text "
      "section; the harness and the libraries are left out).\n")

    a("## Test by test\n")
    a("![Speed, test by test](images/perf/speed.svg)\n")
    a("![Code size, test by test](images/perf/size.svg)\n")
    a("<details><summary>The numbers: warm cycles and code bytes</summary>\n")
    a("| Test | Level | SDK cycles | clang cycles | Speed | SDK bytes | "
      "clang bytes | Size |")
    a("| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |")
    for t in tests:
        for level in LEVELS:
            s, c = idx.get((t, "sdk", level)), idx.get((t, "clang", level))
            if not s or not c:
                why = ("the SDK's result is wrong" if c and
                       any(x["test"] == t and x["compiler"] == "sdk" and
                           x["level"] == level for x in data["results"])
                       else "not run")
                a("| %s | -%s | | | %s | | | |" % (t, level, why))
                continue
            a("| %s | -%s | %d | %d | %.2f | %d | %d | %.2f |" % (
                t, level, s["warm"]["cycles"], c["warm"]["cycles"],
                s["warm"]["cycles"] / c["warm"]["cycles"], s["size"]["code"],
                c["size"]["code"], s["size"]["code"] / c["size"]["code"]))
    a("\n</details>\n")

    a("## Where the cycles go\n")
    a("![Where the cycles go](images/perf/cycles.svg)\n")
    a("| Build | " + " | ".join(p for p, _ in parts) + " |")
    a("| --- |" + " ---: |" * len(parts))
    for name, tot in rows:
        a("| %s | " % name + " | ".join("%d" % tot[k] for _, k in parts) +
          " |")
    a("")

    if len(history) > 1:
        a("## Over the work\n")
        a("Each step is a commit of the compiler work, run on the same tests "
          "(the first is the compiler before it began).\n")
        a("![Speed over the work](images/perf/history-speed.svg)\n")
        a("![Code size over the work](images/perf/history-size.svg)\n")
        a("| Step | Commit | What changed | " +
          " | ".join("-%s speed / size" % l for l in LEVELS) + " |")
        a("| --- | --- | --- |" + " --- |" * len(LEVELS))
        for i, (m, s) in enumerate(history):
            a("| %d | `%s` | %s | " % (i, m.get("commit", "?"),
                                       m.get("title", "")) +
              " | ".join("%s / %s" % (fmt(s[l][0]), fmt(s[l][1]))
                         if l in s else "-" for l in LEVELS) + " |")
        a("")

    a("## Running the tests\n")
    a("With the SDK (`$VMLABS`), Wine, nuon-llvm built and a Nuance "
      "headless runner with the cycle model:\n")
    a("```sh")
    a("perf/nuon-perf.py run --tools build/bin --nuance-cli /path/to/nuance-cli")
    a("perf/nuon-perf.py report perf-build/results.json --wiki ../nuon-llvm.wiki "
      "--history perf/results")
    a("perf/nuon-perf.py profile crc32 --compiler clang --level O2")
    a("perf/nuon-fuzz.py --count 200 --tools build/bin")
    a("```\n")
    a("`perf/README.md` has the details: the options, adding a test, and "
      "the cycle model's parameters.\n")
    with open(os.path.join(args.wiki, "Performance.md"), "w") as f:
        f.write("\n".join(L))
    print("wrote %s and images/perf/*.svg" %
          os.path.join(args.wiki, "Performance.md"))
    return 0
