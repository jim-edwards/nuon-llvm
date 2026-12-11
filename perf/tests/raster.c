/*
 * Drawing into an 8-bit frame buffer: Bresenham lines and flat triangles
 * filled span by span with 16.16 fixed-point edges.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT 792b3486 */

#define W 96
#define H 64
static u8 fb[W * H];

void perf_setup(void)
{
  int i;
  for (i = 0; i < W * H; i++)
    fb[i] = 0;
}

static void line(int x0, int y0, int x1, int y1, u8 c)
{
  int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
  int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
  int err = dx + dy, e2;
  for (;;) {
    fb[y0 * W + x0] = c;
    if (x0 == x1 && y0 == y1)
      break;
    e2 = 2 * err;
    if (e2 >= dy) {
      err += dy;
      x0 += sx;
    }
    if (e2 <= dx) {
      err += dx;
      y0 += sy;
    }
  }
}

static void span(int y, s32 xa, s32 xb, u8 c)
{
  int x, l = xa >> 16, r = xb >> 16;
  u8 *p;
  if (l > r) {
    int t = l;
    l = r;
    r = t;
  }
  if (l < 0) l = 0;
  if (r > W - 1) r = W - 1;
  p = fb + y * W;
  for (x = l; x <= r; x++)
    p[x] = (u8)(p[x] + c);
}

static void triangle(int x0, int y0, int x1, int y1, int x2, int y2, u8 c)
{
  int t, y;
  s32 xa, xb, da, db;
  if (y1 < y0) { t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
  if (y2 < y0) { t = y0; y0 = y2; y2 = t; t = x0; x0 = x2; x2 = t; }
  if (y2 < y1) { t = y1; y1 = y2; y2 = t; t = x1; x1 = x2; x2 = t; }
  if (y2 == y0)
    return;
  da = ((x2 - x0) * 65536) / (y2 - y0);
  xa = x0 << 16;
  xb = x0 << 16;
  db = y1 > y0 ? ((x1 - x0) * 65536) / (y1 - y0) : 0;
  for (y = y0; y < y1; y++, xa += da, xb += db)
    span(y, xa, xb, c);
  xb = x1 << 16;
  db = y2 > y1 ? ((x2 - x1) * 65536) / (y2 - y1) : 0;
  for (y = y1; y < y2; y++, xa += da, xb += db)
    span(y, xa, xb, c);
}

u32 perf_run(void)
{
  u32 h = HASH0, x = 77;
  int i;
  for (i = 0; i < 40; i++) {
    int c[6], k;
    for (k = 0; k < 6; k++) {
      x = x * 1103515245u + 12345u;
      c[k] = (int)((x >> 16) % (k & 1 ? H : W));
    }
    line(c[0], c[1], c[2], c[3], (u8)i);
    triangle(c[0], c[1], c[2], c[3], c[4], c[5], (u8)(i * 3 + 1));
  }
  for (i = 0; i < W * H; i += 7)
    MIX(h, fb[i]);
  return h;
}
