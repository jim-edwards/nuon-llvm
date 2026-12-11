/*
 * A 16.16 fixed-point FIR filter and a biquad: multiplies with shifts, the
 * inner loops of audio code.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT 1f324174 */

#define TAPS 24
#define LEN 1024
static s16 coef[TAPS];
static s16 in[LEN + TAPS];
static s16 out[LEN];

void perf_setup(void)
{
  int i;
  u32 x = 99;
  for (i = 0; i < TAPS; i++)
    coef[i] = (s16)((i < TAPS / 2 ? i + 1 : TAPS - i) * 900 - 4000);
  for (i = 0; i < LEN + TAPS; i++) {
    x = x * 1664525u + 1013904223u;
    in[i] = (s16)(x >> 17) - 16384;
  }
}

static void fir(const s16 *x, s16 *y, int n)
{
  int i, k;
  for (i = 0; i < n; i++) {
    s32 acc = 0;
    for (k = 0; k < TAPS; k++)
      acc += x[i + k] * coef[k];
    acc >>= 15;
    if (acc > 32767)
      acc = 32767;
    else if (acc < -32768)
      acc = -32768;
    y[i] = (s16)acc;
  }
}

static u32 biquad(const s16 *x, int n)
{
  /* 2.14 coefficients */
  s32 b0 = 4096, b1 = 8192, b2 = 4096, a1 = -12000, a2 = 5000;
  s32 x1 = 0, x2 = 0, y1 = 0, y2 = 0;
  u32 h = HASH0;
  int i;
  for (i = 0; i < n; i++) {
    s32 y = (b0 * x[i] + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2) >> 14;
    x2 = x1;
    x1 = x[i];
    y2 = y1;
    y1 = y;
    MIX(h, y);
  }
  return h;
}

u32 perf_run(void)
{
  u32 h = HASH0;
  int i;
  fir(in, out, LEN);
  for (i = 0; i < LEN; i += 8)
    MIX(h, out[i]);
  MIX(h, biquad(out, LEN));
  return h;
}
