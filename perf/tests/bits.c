/*
 * Bit manipulation: population counts, bit reversal, leading zeros,
 * rotations, parity and Gray codes.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT 2057fa36 */

void perf_setup(void) {}

static int popcount(u32 x)
{
  x = x - ((x >> 1) & 0x55555555u);
  x = (x & 0x33333333u) + ((x >> 2) & 0x33333333u);
  x = (x + (x >> 4)) & 0x0f0f0f0fu;
  return (int)((x * 0x01010101u) >> 24);
}

static int popcount_loop(u32 x)
{
  int n = 0;
  while (x) {
    x &= x - 1;
    n++;
  }
  return n;
}

static u32 reverse(u32 x)
{
  x = ((x >> 1) & 0x55555555u) | ((x & 0x55555555u) << 1);
  x = ((x >> 2) & 0x33333333u) | ((x & 0x33333333u) << 2);
  x = ((x >> 4) & 0x0f0f0f0fu) | ((x & 0x0f0f0f0fu) << 4);
  x = ((x >> 8) & 0x00ff00ffu) | ((x & 0x00ff00ffu) << 8);
  return (x >> 16) | (x << 16);
}

static int clz(u32 x)
{
  int n = 0;
  if (!x)
    return 32;
  while (!(x & 0x80000000u)) {
    x <<= 1;
    n++;
  }
  return n;
}

static u32 rotl(u32 x, int r) { return (x << r) | (x >> ((32 - r) & 31)); }

u32 perf_run(void)
{
  u32 h = HASH0, x = 0x12345678u;
  int i;
  for (i = 0; i < 1500; i++) {
    x = x * 1664525u + 1013904223u;
    MIX(h, popcount(x) + popcount_loop(x >> (i & 15)));
    MIX(h, reverse(x));
    MIX(h, clz(x >> (i & 31)));
    MIX(h, rotl(x, i & 31) ^ (x >> 1) ^ x);
    MIX(h, popcount(x ^ (x >> 1)) & 1);
  }
  return h;
}
