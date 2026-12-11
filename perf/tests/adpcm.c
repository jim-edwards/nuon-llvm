/*
 * IMA ADPCM: encoding 16-bit samples to 4-bit codes and decoding them
 * again. Table lookups, clamps and data-dependent branches, as in audio
 * codecs.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT d8adcfa7 */

#define N 1200
static s16 pcm[N], dec[N];
static u8 codes[N / 2];

static const s16 step_table[89] = {
  7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41,
  45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209,
  230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876,
  963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749,
  3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630,
  9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385,
  24623, 27086, 29794, 32767
};
static const s8 index_table[16] = {
  -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8
};

void perf_setup(void)
{
  int i;
  s32 v = 0, d = 300;
  u32 x = 11;
  for (i = 0; i < N; i++) {
    x = x * 1103515245u + 12345u;
    d += (s32)((x >> 16) & 255) - 128;
    if (d > 2000 || d < -2000)
      d = -d / 2;
    v += d;
    if (v > 32767) v = 32767;
    if (v < -32768) v = -32768;
    pcm[i] = (s16)v;
  }
}

static void encode(const s16 *in, u8 *out, int n)
{
  s32 pred = 0;
  int index = 0, i;
  for (i = 0; i < n; i++) {
    s32 step = step_table[index], diff = in[i] - pred, vpdiff;
    int code = 0;
    if (diff < 0) {
      code = 8;
      diff = -diff;
    }
    vpdiff = step >> 3;
    if (diff >= step) { code |= 4; diff -= step; vpdiff += step; }
    step >>= 1;
    if (diff >= step) { code |= 2; diff -= step; vpdiff += step; }
    step >>= 1;
    if (diff >= step) { code |= 1; vpdiff += step; }
    pred += (code & 8) ? -vpdiff : vpdiff;
    if (pred > 32767) pred = 32767;
    else if (pred < -32768) pred = -32768;
    index += index_table[code];
    if (index < 0) index = 0;
    else if (index > 88) index = 88;
    if (i & 1)
      out[i >> 1] |= (u8)(code << 4);
    else
      out[i >> 1] = (u8)code;
  }
}

static void decode(const u8 *in, s16 *out, int n)
{
  s32 pred = 0;
  int index = 0, i;
  for (i = 0; i < n; i++) {
    int code = (i & 1) ? in[i >> 1] >> 4 : in[i >> 1] & 15;
    s32 step = step_table[index], vpdiff = step >> 3;
    if (code & 4) vpdiff += step;
    if (code & 2) vpdiff += step >> 1;
    if (code & 1) vpdiff += step >> 2;
    pred += (code & 8) ? -vpdiff : vpdiff;
    if (pred > 32767) pred = 32767;
    else if (pred < -32768) pred = -32768;
    index += index_table[code];
    if (index < 0) index = 0;
    else if (index > 88) index = 88;
    out[i] = (s16)pred;
  }
}

u32 perf_run(void)
{
  u32 h = HASH0;
  int i;
  encode(pcm, codes, N);
  decode(codes, dec, N);
  for (i = 0; i < N; i += 5)
    MIX(h, dec[i]);
  MIX(h, codes[N / 4]);
  return h;
}
