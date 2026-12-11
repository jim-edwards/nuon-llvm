/*
 * Block moves written out: byte and word copies, fills, structure copies
 * and a 16-bit pixel copy with stride. The code memcpy-like loops make.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT ca23400f */

#define N 2048
static u32 wa[N / 4], wb[N / 4];
static u8 ba[N], bb[N];
static u16 pix[64 * 32], pix2[64 * 32];

struct rec {
  s32 x, y, z;
  u16 a, b;
  u8 tag[8];
};
static struct rec ra[32], rb[32];

void perf_setup(void)
{
  int i;
  for (i = 0; i < N; i++)
    ba[i] = (u8)(i * 13 + 7);
  for (i = 0; i < N / 4; i++)
    wa[i] = (u32)i * 2654435761u;
  for (i = 0; i < 64 * 32; i++)
    pix[i] = (u16)(i * 37);
  for (i = 0; i < 32; i++) {
    ra[i].x = i;
    ra[i].y = -i;
    ra[i].z = i * i;
    ra[i].a = (u16)i;
    ra[i].b = (u16)(i * 3);
    ra[i].tag[i & 7] = (u8)i;
  }
}

static void copy_bytes(u8 *d, const u8 *s, int n)
{
  while (n--)
    *d++ = *s++;
}

static void copy_words(u32 *d, const u32 *s, int n)
{
  int i;
  for (i = 0; i < n; i++)
    d[i] = s[i];
}

static void fill_words(u32 *d, u32 v, int n)
{
  while (n-- > 0)
    *d++ = v;
}

static void blit(u16 *d, const u16 *s, int w, int h, int dstride, int sstride)
{
  int x, y;
  for (y = 0; y < h; y++) {
    for (x = 0; x < w; x++)
      d[x] = s[x];
    d += dstride;
    s += sstride;
  }
}

u32 perf_run(void)
{
  u32 h = HASH0;
  int i;
  copy_bytes(bb, ba, N);
  copy_bytes(bb + 1, ba + 3, N - 8);
  copy_words(wb, wa, N / 4);
  fill_words(wa + 16, 0x5a5a5a5au, N / 4 - 32);
  blit(pix2, pix, 48, 24, 64, 64);
  blit(pix2 + 3, pix + 5, 40, 20, 64, 64);
  for (i = 0; i < 32; i++)
    rb[31 - i] = ra[i];
  for (i = 0; i < N; i += 16)
    MIX(h, bb[i] + bb[i + 1]);
  for (i = 0; i < N / 4; i += 8)
    MIX(h, wb[i] ^ wa[i]);
  for (i = 0; i < 64 * 32; i += 4)
    MIX(h, pix2[i]);
  for (i = 0; i < 32; i++)
    MIX(h, rb[i].x + rb[i].y + rb[i].z + rb[i].a + rb[i].b + rb[i].tag[i & 7]);
  for (i = 0; i < N / 4; i++)
    wa[i] = (u32)i * 2654435761u;
  return h;
}
