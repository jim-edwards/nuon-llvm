/*
 * Single-precision floating point, in software on the MPE: transforming
 * vertices by a 4x4 matrix, a perspective divide, and normalising vectors
 * with a Newton square root.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* The SDK's float routines truncate where the host rounds, so the
   checksum is checked against the SDK's -O0 build instead.
   PERF_EXPECT sdk */

#define N 48
static float verts[N][4], out[N][4];
static float m[4][4];

void perf_setup(void)
{
  int i, j;
  for (i = 0; i < N; i++) {
    verts[i][0] = (float)((i * 7) % 23 - 11);
    verts[i][1] = (float)((i * 5) % 19 - 9);
    verts[i][2] = (float)((i * 3) % 17 + 8);
    verts[i][3] = 1.0f;
  }
  for (i = 0; i < 4; i++)
    for (j = 0; j < 4; j++)
      m[i][j] = (i == j) ? 1.5f : (float)(i - j) * 0.125f;
}

static void transform(void)
{
  int i, j;
  for (i = 0; i < N; i++)
    for (j = 0; j < 4; j++)
      out[i][j] = m[j][0] * verts[i][0] + m[j][1] * verts[i][1] +
                  m[j][2] * verts[i][2] + m[j][3] * verts[i][3];
}

static float approx_sqrt(float x)
{
  float r = x > 1.0f ? x * 0.5f : 1.0f;
  int i;
  for (i = 0; i < 6; i++)
    r = 0.5f * (r + x / r);
  return r;
}

u32 perf_run(void)
{
  u32 h = HASH0;
  int i;
  transform();
  for (i = 0; i < N; i++) {
    float w = out[i][3] != 0.0f ? out[i][3] : 1.0f;
    float sx = out[i][0] / w * 160.0f, sy = out[i][1] / w * 120.0f;
    float len = approx_sqrt(out[i][0] * out[i][0] + out[i][1] * out[i][1] +
                            out[i][2] * out[i][2]);
    MIX(h, (s32)(sx * 4.0f));
    MIX(h, (s32)(sy * 4.0f));
    MIX(h, (s32)(len * 16.0f));
    MIX(h, out[i][2] < out[i][0]);
  }
  return h;
}
