/*
 * Pixel work on bytes: alpha blending RGBA pixels channel by channel,
 * packing to 16-bit RGB 5:6:5 and a 3x3 box filter on an 8-bit image.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT cd25ef37 */

#define W 48
#define H 24
static u8 src[W * H * 4], dst[W * H * 4];
static u16 rgb[W * H];
static u8 grey[W * H], blur[W * H];

void perf_setup(void)
{
  int i;
  for (i = 0; i < W * H * 4; i++) {
    src[i] = (u8)(i * 7 + (i >> 5));
    dst[i] = (u8)(255 - i * 3);
  }
  for (i = 0; i < W * H; i++)
    grey[i] = (u8)((i * 29) ^ (i >> 3));
}

static void blend(u8 *d, const u8 *s, int n)
{
  int i;
  for (i = 0; i < n; i++, d += 4, s += 4) {
    u32 a = s[3];
    d[0] = (u8)((s[0] * a + d[0] * (255 - a)) / 255);
    d[1] = (u8)((s[1] * a + d[1] * (255 - a)) >> 8);
    d[2] = (u8)((s[2] * a + d[2] * (255 - a)) >> 8);
  }
}

static void pack565(u16 *d, const u8 *s, int n)
{
  int i;
  for (i = 0; i < n; i++, s += 4)
    d[i] = (u16)(((s[0] >> 3) << 11) | ((s[1] >> 2) << 5) | (s[2] >> 3));
}

static void box(u8 *d, const u8 *s)
{
  int x, y;
  for (y = 1; y < H - 1; y++)
    for (x = 1; x < W - 1; x++) {
      const u8 *p = s + y * W + x;
      u32 sum = p[-W - 1] + p[-W] + p[-W + 1] + p[-1] + p[0] + p[1] +
                p[W - 1] + p[W] + p[W + 1];
      d[y * W + x] = (u8)(sum / 9);
    }
}

u32 perf_run(void)
{
  u32 h = HASH0;
  int i;
  blend(dst, src, W * H);
  pack565(rgb, dst, W * H);
  box(blur, grey);
  for (i = 0; i < W * H; i += 3)
    MIX(h, rgb[i] + (blur[i] << 16));
  return h;
}
