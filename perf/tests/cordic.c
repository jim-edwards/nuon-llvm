/*
 * Fixed-point maths without a divider: CORDIC sine and cosine, an integer
 * square root and a 16.16 reciprocal by Newton steps.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT fcae3d48 */

/* atan(2^-i) in 2.30 radians */
static const s32 atans[16] = {
  843314857, 497837829, 263043837, 133525159, 67021687, 33543516, 16775851,
  8388437, 4194283, 2097149, 1048576, 524288, 262144, 131072, 65536, 32768
};

void perf_setup(void) {}

static void cordic(s32 angle, s32 *s, s32 *c)
{
  s32 x = 652032874, y = 0, t; /* K in 2.30 */
  int i;
  for (i = 0; i < 16; i++) {
    if (angle >= 0) {
      t = x - (y >> i);
      y = y + (x >> i);
      angle -= atans[i];
    } else {
      t = x + (y >> i);
      y = y - (x >> i);
      angle += atans[i];
    }
    x = t;
  }
  *s = y;
  *c = x;
}

static u32 isqrt(u32 v)
{
  u32 r = 0, b = 1u << 30;
  while (b > v)
    b >>= 2;
  while (b) {
    if (v >= r + b) {
      v -= r + b;
      r = (r >> 1) + b;
    } else
      r >>= 1;
    b >>= 2;
  }
  return r;
}

static s32 recip(s32 d) /* 1/d, d in [1, 2) as 16.16 */
{
  s32 x = 0x10000 * 3 / 2 - (d >> 1);
  int i;
  for (i = 0; i < 4; i++)
    x = (s32)(((s64)x * (0x20000 - (s32)(((s64)d * x) >> 16))) >> 16);
  return x;
}

u32 perf_run(void)
{
  u32 h = HASH0;
  s32 a, s, c;
  u32 i;
  for (a = -1600000000; a < 1600000000; a += 25000000) {
    cordic(a, &s, &c);
    MIX(h, s >> 8);
    MIX(h, c >> 8);
  }
  for (i = 1; i < 60000; i += 211)
    MIX(h, isqrt(i * i + i * 7));
  for (i = 0x10000; i < 0x20000; i += 0x400)
    MIX(h, recip((s32)i));
  return h;
}
