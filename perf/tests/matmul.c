/*
 * Integer matrix products: nested loops, multiplies and array indexing.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT 9a2e52dc */

#define N 20
static s32 a[N][N], b[N][N], c[N][N];

void perf_setup(void)
{
  int i, j;
  for (i = 0; i < N; i++)
    for (j = 0; j < N; j++) {
      a[i][j] = (i * 7 + j * 3) % 17 - 8;
      b[i][j] = (i * 5 + j * 11) % 13 - 6;
    }
}

static void mul(s32 (*x)[N], s32 (*y)[N], s32 (*z)[N])
{
  int i, j, k;
  for (i = 0; i < N; i++)
    for (j = 0; j < N; j++) {
      s32 s = 0;
      for (k = 0; k < N; k++)
        s += x[i][k] * y[k][j];
      z[i][j] = s;
    }
}

u32 perf_run(void)
{
  u32 h = HASH0;
  int i, j, r;
  for (r = 0; r < 4; r++) {
    mul(a, b, c);
    for (i = 0; i < N; i++)
      for (j = 0; j < N; j++)
        b[i][j] = (c[i][j] >> 4) + (b[i][j] & 7) - 3;
  }
  for (i = 0; i < N; i++)
    for (j = 0; j < N; j++)
      MIX(h, c[i][j]);
  return h;
}
