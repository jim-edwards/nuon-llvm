/*
 * An 8x8 integer inverse DCT, rows then columns (the AAN-style butterflies
 * of JPEG and MPEG decoders), over a set of coefficient blocks.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT 968a1e2a */

#define BLOCKS 24
static s16 coefs[BLOCKS][64];
static u8 pixels[BLOCKS][64];

#define C1 4017 /* cos(pi/16) << 12 */
#define C2 3784
#define C3 3406
#define C5 2276
#define C6 1567
#define C7 799
#define S2 2896 /* sqrt(2)/2 << 12 */

void perf_setup(void)
{
  int b, i;
  u32 x = 23;
  for (b = 0; b < BLOCKS; b++)
    for (i = 0; i < 64; i++) {
      x = x * 1103515245u + 12345u;
      coefs[b][i] = (i == 0) ? (s16)((x >> 20) & 1023) - 256
                   : (i < 10 ? (s16)((s32)((x >> 16) & 127) - 64) : 0);
    }
}

static void idct1(s32 *v, int stride)
{
  s32 x0 = v[0], x1 = v[stride * 4], x2 = v[stride * 2], x3 = v[stride * 6];
  s32 x4 = v[stride * 1], x5 = v[stride * 7], x6 = v[stride * 5], x7 = v[stride * 3];
  s32 a0, a1, a2, a3, b0, b1, b2, b3, t;

  a0 = (x0 + x1) * 4096;
  a1 = (x0 - x1) * 4096;
  t = (x2 + x3) * C6;
  a2 = t - x3 * (C2 + C6);
  a3 = t + x2 * (C2 - C6);
  b0 = a0 + a3;
  b3 = a0 - a3;
  b1 = a1 + a2;
  b2 = a1 - a2;

  a0 = x4 * C7 - x5 * C1;
  a3 = x4 * C1 + x5 * C7;
  a1 = x6 * C3 - x7 * C5;
  a2 = x6 * C5 + x7 * C3;
  x4 = a0 + a1;
  a1 = a0 - a1;
  x7 = a3 + a2;
  a2 = a3 - a2;
  x5 = ((a2 - a1) >> 12) * S2;
  x6 = ((a2 + a1) >> 12) * S2;

  v[0] = (b0 + x7) >> 12;
  v[stride * 7] = (b0 - x7) >> 12;
  v[stride * 1] = (b1 + x6) >> 12;
  v[stride * 6] = (b1 - x6) >> 12;
  v[stride * 2] = (b2 + x5) >> 12;
  v[stride * 5] = (b2 - x5) >> 12;
  v[stride * 3] = (b3 + x4) >> 12;
  v[stride * 4] = (b3 - x4) >> 12;
}

static void idct(const s16 *in, u8 *out)
{
  s32 t[64];
  int i;
  for (i = 0; i < 64; i++)
    t[i] = in[i];
  for (i = 0; i < 8; i++)
    idct1(t + i * 8, 1);
  for (i = 0; i < 8; i++)
    idct1(t + i, 8);
  for (i = 0; i < 64; i++) {
    s32 v = (t[i] >> 3) + 128;
    out[i] = (u8)(v < 0 ? 0 : v > 255 ? 255 : v);
  }
}

u32 perf_run(void)
{
  u32 h = HASH0;
  int b, i;
  for (b = 0; b < BLOCKS; b++)
    idct(coefs[b], pixels[b]);
  for (b = 0; b < BLOCKS; b++)
    for (i = 0; i < 64; i += 3)
      MIX(h, pixels[b][i]);
  return h;
}
