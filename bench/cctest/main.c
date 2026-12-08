/*
 * cctest: the runner. It runs the feature tests and the benchmarks, shows
 * the results on screen as it goes, and ends by cycling through a summary
 * screen and data pages that a program can read back from a screenshot or
 * a video capture (see utils/nuon-cctest.py).
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * Screen: 360x240, 32-bit YCrCb, drawn with mml2d fills, text in 8x8 cells
 * with a 5x7 font of its own (font.h): 45 columns and 30 rows, of which the
 * first and last are left in the margins a television may hide.
 *
 * Data pages: a grid of 4x4-pixel cells, 81 wide and 54 high, from (18, 12).
 * The top row and the left column alternate white and black, starting
 * white, so a reader can find every row and column; the last row and the
 * last column are white. The other 79x52 cells hold bits, white for 1, in
 * rows, the most significant bit of each byte first:
 *
 *   "NCT", page, pages, length (2 bytes), data, CRC-32 of all of it (4)
 *
 * The pages' data, joined, is the results record (all numbers big-endian):
 *
 *   version (1, now 2), build (32 bytes, NUL-padded), the other compiler's
 *   build (32), features (1), benchmarks (1),
 *   per feature: checksum (4), status (1),
 *   per benchmark: checksum (4), status (1), microseconds (4), units (4),
 *     and for the other compiler's copy: status (1), microseconds (4)
 *
 * Status: 1 passed, 0 failed, 2 no expected value (expected.h is empty),
 * 3 not in this build.
 *
 * The C benchmarks are in the build twice: compiled by this build's
 * compiler and, as alt_b_..., by the other one (see bench.c), so each build
 * compares the two compilers' code on the same machine.
 */
#include <stdio.h>
#include <string.h>
#include <nuon/mml2d.h>
#include <nuon/bios.h>
#include <nuon/time.h>
#include "cctest.h"
#include "expected.h"
#include "font.h"

#ifndef BUILD
#define BUILD "unknown"
#endif
#ifndef ALT_BUILD
#define ALT_BUILD "none"
#endif
#ifdef HAVE_ALT
#define ALTFN(f) alt_##f
#else
#define ALTFN(f) 0
#endif

/* With CCTEST_TRACE, each test also says when it starts and what it got,
   through kprintf (which Nuance's headless runner can save). */
#ifdef CCTEST_TRACE
extern void kprintf(const char *fmt, ...);
#define TRACE(args) kprintf args
#else
#define TRACE(args)
#endif

#define W 360
#define H 240
#define NBUF 3

/* Colours, 32-bit YCrCb. */
#define C_BG 0x1A7AA400     /* dark blue */
#define C_TITLE 0x2F7AC000  /* blue */
#define C_TEXT 0xB4808000   /* light grey */
#define C_DIM 0x60808000    /* grey */
#define C_OK 0x91223600     /* green */
#define C_FAIL 0x51F05A00   /* red */
#define C_WARN 0xD2921000   /* yellow */
#define C_BAR 0xAA10A600    /* cyan */
#define C_BLACK 0x10808000
#define C_WHITE 0xEB808000

static mmlSysResources sysres;
static mmlGC gc;
static mmlDisplayPixmap screens[NBUF];

/*---------------------------------------------------------------------------
 * Checksums and helpers the tests share.
 *-------------------------------------------------------------------------*/

volatile s32 v_zero = 0, v_one = 1, v_two = 2, v_minus1 = -1,
             v_big = 0x7fffffff;
volatile u32 v_u7 = 7;

u32 mix(u32 h, u32 v) {
  int i;
  for (i = 0; i < 4; i++) {
    h ^= (v >> 24) & 0xff;
    h *= 16777619u;
    v <<= 8;
  }
  return h;
}

u32 mix64(u32 h, u64 v) { return mix(mix(h, (u32)(v >> 32)), (u32)v); }

u32 mixf(u32 h, float f) {
  union { float f; u32 u; } x;
  x.f = f;
  return mix(h, x.u);
}

u32 mixd(u32 h, double d) {
  union { double d; u64 u; } x;
  x.d = d;
  return mix64(h, x.u);
}

u32 mixs(u32 h, const char *s) {
  while (*s)
    h = mix(h, (u8)*s++);
  return mix(h, 0);
}

u32 mixmem(u32 h, const void *p, unsigned n) {
  const u8 *b = (const u8 *)p;
  while (n--)
    h = mix(h, *b++);
  return h;
}

u32 opaque(u32 x) { return x + (u32)v_zero; }
s32 opaques(s32 x) { return x + v_zero; }

u32 rnd(u32 *state) {
  *state = *state * 1664525u + 1013904223u;
  return *state >> 8;
}

/*---------------------------------------------------------------------------
 * Drawing.
 *-------------------------------------------------------------------------*/

static void fill(int s, int x, int y, int w, int h, u32 color) {
  m2dRect r;
  if (w <= 0 || h <= 0)
    return;
  m2dSetRect(&r, x, y, x + w, y + h);
  m2dFillColr(&gc, &screens[s], &r, color);
}

/* Text on a background, in 8x8 cells, with the 5x7 font: each run of set
   pixels in a glyph's row is one fill. */
static void text(int s, int col, int row, u32 fg, u32 bg, const char *str) {
  int x = col * 8, y = row * 8, r, b, start;
  fill(s, x, y, (int)strlen(str) * 8, 8, bg);
  for (; *str; str++, x += 8) {
    unsigned c = (unsigned char)*str;
    if (c < 32 || c > 126)
      c = '?';
    for (r = 0; r < 7; r++) {
      unsigned bits = font5x7[c - 32][r];
      for (b = 4; b >= 0; b--) {
        if (!(bits >> b & 1))
          continue;
        start = b;
        while (b > 0 && bits >> (b - 1) & 1)
          b--;
        fill(s, x + 1 + 4 - start, y + r, start - b + 1, 1, fg);
      }
    }
  }
}

static void show(int s) {
  mmlSimpleVideoSetup(&screens[s], &sysres, eTwoTapVideoFilter);
}

/*---------------------------------------------------------------------------
 * Time.
 *-------------------------------------------------------------------------*/

static u32 now_us(void) {
  long secs, usecs;
  _TimeElapsed(&secs, &usecs);
  return (u32)secs * 1000000u + (u32)usecs;
}

static void wait_ms(u32 ms) {
  u32 t0 = now_us();
  while (now_us() - t0 < ms * 1000u)
    _VidSync(1);
}

/*---------------------------------------------------------------------------
 * The tests.
 *-------------------------------------------------------------------------*/

struct feature {
  const char *name;
  u32 (*fn)(void);
};

static const struct feature features[] = {
    {"int32", t_int32},       {"int8/16", t_int_small}, {"int64", t_int64},
    {"divmod", t_divmod},     {"shift", t_shift},       {"compare", t_compare},
    {"convert", t_convert},   {"bitops", t_bitops},     {"float", t_float},
    {"double", t_double},     {"fconv", t_fconv},       {"libm", t_math},
    {"struct", t_struct},     {"structarg", t_struct_pass},
    {"union", t_union},       {"bitfield", t_bitfield}, {"array", t_array},
    {"pointer", t_pointer},   {"funcptr", t_funcptr},   {"string", t_string},
    {"switch", t_switch},     {"loops", t_loops},       {"goto", t_goto},
    {"recursion", t_recursion}, {"varargs", t_varargs},
    {"manyargs", t_manyargs}, {"setjmp", t_setjmp},     {"static", t_static},
    {"volatile", t_volatile}, {"alloca", t_alloca},     {"gnu-ext", t_gnu},
    {"libc", t_libc},         {"sprintf", t_sprintf},   {"qsort", t_qsort},
    {"ctype", t_ctype},       {"bigframe", t_bigframe},
    {"c++class", t_cxx_class}, {"c++virt", t_cxx_virtual},
    {"c++tmpl", t_cxx_template}, {"c++except", t_cxx_except},
    {"c++rtti", t_cxx_rtti},  {"c++ctor", t_cxx_ctor},
};
#define NFEAT (sizeof(features) / sizeof(features[0]))

struct benchmark {
  const char *name;
  u32 (*fn)(u32 n);
  u32 (*alt)(u32 n); /* the other compiler's copy, if any */
  u32 unit;          /* units of work per step; the run is STEPS steps */
};

static const struct benchmark benches[] = {
    {"dhry", b_dhry, ALTFN(b_dhry), 4},
    {"sieve", b_sieve, ALTFN(b_sieve), 1},
    {"fib", b_fib, ALTFN(b_fib), 2},
    {"matmul", b_matmul, ALTFN(b_matmul), 2},
    {"crc32", b_crc32, ALTFN(b_crc32), 16},
    {"qsort", b_qsort, ALTFN(b_qsort), 2},
    {"sort", b_sort, ALTFN(b_sort), 2},
    {"list", b_list, ALTFN(b_list), 4},
    {"strings", b_strops, ALTFN(b_strops), 10},
    {"memcpy", b_memcpy, ALTFN(b_memcpy), 40},
    {"fir", b_fir, ALTFN(b_fir), 6},
    {"float", b_float, ALTFN(b_float), 6},
    {"double", b_double, ALTFN(b_double), 1},
    {"int64", b_int64, ALTFN(b_int64), 40},
    {"divide", b_divide, ALTFN(b_divide), 8},
    {"interp", b_interp, ALTFN(b_interp), 6},
    {"hash", b_hash, ALTFN(b_hash), 5},
    {"bits", b_bits, ALTFN(b_bits), 192},
    {"struct", b_struct, ALTFN(b_struct), 32},
    {"calls", b_calls, ALTFN(b_calls), 56},
    {"c++virt", b_cxx_virtual, 0, 40},
    {"c++tmpl", b_cxx_template, 0, 40},
};
#define NBENCH (sizeof(benches) / sizeof(benches[0]))
#define STEPS 16

static u32 feat_sum[NFEAT];
static u8 feat_status[NFEAT];
static u32 bench_sum[NBENCH], bench_us[NBENCH], alt_us[NBENCH];
static u8 bench_status[NBENCH], alt_status[NBENCH];

#ifdef HAVE_EXPECTED
static u8 check(u32 got, u32 want) { return got == want; }
#else
static u8 check(u32 got, u32 want) {
  (void)got;
  (void)want;
  return 2;
}
#define EXPECT_FEAT(i) 0
#define EXPECT_BENCH(i) 0
#endif

/* Layout of the main screen. */
#define FEAT_ROW 3
#define FEAT_ROWS 14
#define FEAT_COLW 15
#define BENCH_ROW 18
#define BENCH_ROWS 11
#define BENCH_COLW 22 /* name 8, time 7 (from 9), ratio 4 (from 17) */

static void feat_cell(unsigned i, int *col, int *row) {
  *col = 1 + (int)(i / FEAT_ROWS) * FEAT_COLW;
  *row = FEAT_ROW + (int)(i % FEAT_ROWS);
}

static void bench_cell(unsigned i, int *col, int *row) {
  *col = 1 + (int)(i / BENCH_ROWS) * BENCH_COLW;
  *row = BENCH_ROW + (int)(i % BENCH_ROWS);
}

static void draw_feature(unsigned i, int state) {
  int col, row;
  feat_cell(i, &col, &row);
  text(0, col, row, state < 0 ? C_DIM : C_TEXT, C_BG, features[i].name);
  if (state == -2)
    text(0, col + 10, row, C_WARN, C_BG, "....");
  else if (state >= 0)
    text(0, col + 10, row, state == 1 ? C_OK : state == 0 ? C_FAIL : C_WARN,
         C_BG, state == 1 ? "ok  " : state == 0 ? "FAIL" : "??  ");
}

/* Microseconds as "123.4ms" in 7 characters. */
static void fmt_ms(char *buf, u32 us) {
  if (us >= 10000000u)
    sprintf(buf, "%5lus ", (unsigned long)(us / 1000000u));
  else if (us >= 1000000u)
    sprintf(buf, "%5lums", (unsigned long)(us / 1000u));
  else
    sprintf(buf, "%3lu.%01lums", (unsigned long)(us / 1000u),
            (unsigned long)(us / 100u % 10u));
}

/* A benchmark's line: its time, and the other compiler's time over it. */
static void draw_bench(unsigned i, int state, u32 us, u32 other) {
  int col, row;
  char buf[32];
  bench_cell(i, &col, &row);
  text(0, col, row, state < 0 ? C_DIM : C_TEXT, C_BG, benches[i].name);
  if (state < 0)
    return;
  fill(0, (col + 9) * 8, row * 8, 96, 8, C_BG); /* the progress bar */
  if (state == 0) {
    text(0, col + 9, row, C_FAIL, C_BG, "FAIL       ");
    return;
  }
  fmt_ms(buf, us);
  text(0, col + 9, row, state == 1 ? C_TEXT : C_WARN, C_BG, buf);
  if (other && us) {
    unsigned pct = (unsigned)((u64)other * 100u / us);
    sprintf(buf, "%3u%%", pct > 999 ? 999 : pct);
    text(0, col + 17, row, pct >= 100 ? C_OK : C_WARN, C_BG, buf);
  } else {
    text(0, col + 17, row, C_DIM, C_BG, "   -");
  }
}

/* The progress bar of the benchmark running, in its own cell. */
static void draw_progress(unsigned i, unsigned step, unsigned steps) {
  int col, row;
  bench_cell(i, &col, &row);
  fill(0, (col + 9) * 8, row * 8 + 2, 96, 4, C_DIM);
  fill(0, (col + 9) * 8, row * 8 + 2, (int)(96 * step / steps), 4, C_BAR);
}

/* The overall progress bar in the title line. */
static void draw_overall(unsigned done, unsigned total) {
  fill(0, 232, 12, 112, 6, C_DIM);
  fill(0, 232, 12, (int)(112 * done / total), 6, C_OK);
}

/*---------------------------------------------------------------------------
 * Data pages.
 *-------------------------------------------------------------------------*/

#define GRID_X 18
#define GRID_Y 12
#define CELL 4
#define GRID_W 81
#define GRID_H 54
#define PAGE_BYTES (((GRID_W - 2) * (GRID_H - 2)) / 8)
#define PAGE_DATA (PAGE_BYTES - 11)

static u8 record[1024];
static unsigned record_len;

static void put8(u32 v) { record[record_len++] = (u8)v; }
static void put32(u32 v) {
  put8(v >> 24);
  put8(v >> 16);
  put8(v >> 8);
  put8(v);
}

static u32 crc32(const u8 *p, unsigned n) {
  u32 c = 0xffffffffu;
  int k;
  while (n--) {
    c ^= *p++;
    for (k = 0; k < 8; k++)
      c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
  }
  return ~c;
}

static void put_string(const char *s) {
  char buf[32];
  unsigned i;
  memset(buf, 0, sizeof buf);
  strncpy(buf, s, sizeof buf - 1);
  for (i = 0; i < sizeof buf; i++)
    put8((u8)buf[i]);
}

static void build_record(void) {
  unsigned i;
  record_len = 0;
  put8(2);
  put_string(BUILD);
  put_string(ALT_BUILD);
  put8(NFEAT);
  put8(NBENCH);
  for (i = 0; i < NFEAT; i++) {
    put32(feat_sum[i]);
    put8(feat_status[i]);
  }
  for (i = 0; i < NBENCH; i++) {
    put32(bench_sum[i]);
    put8(bench_status[i]);
    put32(bench_us[i]);
    put32(benches[i].unit * STEPS);
    put8(alt_status[i]);
    put32(alt_us[i]);
  }
}

/* Draws runs of equal cells as one rectangle each. */
static void draw_page(int s, const u8 *bytes, unsigned n) {
  int r, c, start;
  unsigned bit = 0;
  static u8 cells[GRID_W];
  fill(s, 0, 0, W, H, C_BLACK);
  for (r = 0; r < GRID_H; r++) {
    for (c = 0; c < GRID_W; c++) {
      int on;
      if (r == 0)
        on = !(c & 1);
      else if (c == 0)
        on = !(r & 1);
      else if (r == GRID_H - 1 || c == GRID_W - 1)
        on = 1;
      else {
        on = bit / 8 < n && (bytes[bit / 8] >> (7 - bit % 8)) & 1;
        bit++;
      }
      cells[c] = (u8)on;
    }
    for (c = 0; c < GRID_W; c = start) {
      start = c;
      while (start < GRID_W && cells[start] == cells[c])
        start++;
      if (cells[c])
        fill(s, GRID_X + c * CELL, GRID_Y + r * CELL, (start - c) * CELL,
             CELL, C_WHITE);
    }
  }
}

static unsigned make_pages(void) {
  unsigned pages = (record_len + PAGE_DATA - 1) / PAGE_DATA, p;
  if (pages > NBUF - 1)
    pages = NBUF - 1;
  for (p = 0; p < pages; p++) {
    static u8 buf[PAGE_BYTES];
    unsigned off = p * PAGE_DATA, len = record_len - off, n = 0;
    u32 crc;
    if (len > PAGE_DATA)
      len = PAGE_DATA;
    buf[n++] = 'N';
    buf[n++] = 'C';
    buf[n++] = 'T';
    buf[n++] = (u8)p;
    buf[n++] = (u8)pages;
    buf[n++] = (u8)(len >> 8);
    buf[n++] = (u8)len;
    memcpy(buf + n, record + off, len);
    n += len;
    crc = crc32(buf, n);
    buf[n++] = (u8)(crc >> 24);
    buf[n++] = (u8)(crc >> 16);
    buf[n++] = (u8)(crc >> 8);
    buf[n++] = (u8)crc;
    draw_page(1 + (int)p, buf, n);
  }
  return pages;
}

/*---------------------------------------------------------------------------
 * Main.
 *-------------------------------------------------------------------------*/

int main(void) {
  unsigned i, step, pages, passed = 0, bpassed = 0;
  u32 total_us = 0, total_own = 0, total_alt = 0;
  char buf[64];

  mmlPowerUpGraphics(&sysres);
  mmlInitGC(&gc, &sysres);
  for (i = 0; i < NBUF; i++)
    mmlInitDisplayPixmaps(&screens[i], &sysres, W, H, e888Alpha, 1, NULL);
  fill(0, 0, 0, W, H, C_BG);
  fill(0, 0, 8, W, 16, C_TITLE);
  show(0);

  text(0, 1, 1, C_WARN, C_TITLE, "NUON cctest 1");
  text(0, 15, 1, C_TEXT, C_TITLE, BUILD);
  text(0, 1, 2, C_DIM, C_TITLE, "features");
  text(0, 1, BENCH_ROW - 1, C_DIM, C_BG, "benchmarks     time   vs");
  text(0, 20, 2, C_DIM, C_TITLE, "vs " ALT_BUILD);
  for (i = 0; i < NFEAT; i++)
    draw_feature(i, -1);
  for (i = 0; i < NBENCH; i++)
    draw_bench(i, -1, 0, 0);

  for (i = 0; i < NFEAT; i++) {
    draw_feature(i, -2);
    TRACE(("feature %s\n", features[i].name));
    feat_sum[i] = features[i].fn();
    TRACE(("  %08lx\n", (unsigned long)feat_sum[i]));
    feat_status[i] = check(feat_sum[i], EXPECT_FEAT(i));
    passed += feat_status[i] == 1;
    draw_feature(i, feat_status[i]);
    draw_overall(i + 1, NFEAT + NBENCH);
  }

  for (i = 0; i < NBENCH; i++) {
    const struct benchmark *b = &benches[i];
    unsigned steps = b->alt ? 2 * STEPS : STEPS;
    u32 sum = HASH0, us = 0, asum = HASH0, aus = 0;
    for (step = 0; step < STEPS; step++) {
      u32 t0, r;
      draw_progress(i, step, steps);
      if (!step)
        TRACE(("bench %s\n", b->name));
      t0 = now_us();
      r = b->fn(b->unit);
      us += now_us() - t0;
      sum = mix(sum, r);
    }
    for (step = 0; b->alt && step < STEPS; step++) {
      u32 t0, r;
      draw_progress(i, STEPS + step, steps);
      t0 = now_us();
      r = b->alt(b->unit);
      aus += now_us() - t0;
      asum = mix(asum, r);
    }
    bench_sum[i] = sum;
    bench_us[i] = us;
    bench_status[i] = check(sum, EXPECT_BENCH(i));
    alt_us[i] = aus;
    alt_status[i] = b->alt ? check(asum, EXPECT_BENCH(i)) : 3;
    TRACE(("  %08lx %lu us, other %08lx %lu us\n", (unsigned long)sum,
           (unsigned long)us, (unsigned long)asum, (unsigned long)aus));
    bpassed += bench_status[i] == 1 && alt_status[i] != 0;
    total_us += us;
    if (b->alt) {
      total_alt += aus;
      total_own += us;
    }
    draw_bench(i, alt_status[i] == 0 ? 0 : bench_status[i], us, aus);
    draw_overall(NFEAT + i + 1, NFEAT + NBENCH);
  }

  /* Totals in the two header lines. */
  sprintf(buf, "%u/%u ok", passed, (unsigned)NFEAT);
  text(0, 11, 2, passed == NFEAT ? C_OK : C_FAIL, C_TITLE, buf);
  sprintf(buf, "%u/%u ok", bpassed, (unsigned)NBENCH);
  text(0, 1, BENCH_ROW - 1, bpassed == NBENCH ? C_OK : C_FAIL, C_BG,
       "                           ");
  text(0, 1, BENCH_ROW - 1, bpassed == NBENCH ? C_OK : C_FAIL, C_BG, buf);
  fmt_ms(buf, total_us);
  text(0, 11, BENCH_ROW - 1, C_TEXT, C_BG, "total");
  text(0, 17, BENCH_ROW - 1, C_TEXT, C_BG, buf);
  if (total_alt && total_own) {
    unsigned pct = (unsigned)((u64)total_alt * 100u / total_own);
    sprintf(buf, "%u%%", pct);
    text(0, 25, BENCH_ROW - 1, pct >= 100 ? C_OK : C_WARN, C_BG, buf);
  }

  build_record();
  pages = make_pages();
  for (;;) {
    show(0);
    wait_ms(8000);
    for (i = 0; i < pages; i++) {
      show(1 + (int)i);
      wait_ms(3000);
    }
  }
  return 0;
}
