/*
 * 64-bit integers: additions with carries, multiplies, shifts, compares and
 * a 64-bit random number generator, as timers and fixed-point code use them.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT a8057035 */

void perf_setup(void) {}

static u64 xorshift(u64 x)
{
  x ^= x << 13;
  x ^= x >> 7;
  x ^= x << 17;
  return x;
}

u32 perf_run(void)
{
  u32 h = HASH0;
  u64 x = 0x9e3779b97f4a7c15ull, acc = 0;
  s64 s = 0;
  int i;
  for (i = 0; i < 600; i++) {
    x = xorshift(x);
    acc += x >> 3;
    s = (s64)((u64)s + (u64)((s64)(s32)(u32)x * (s32)(u32)(x >> 40)));
    if ((s64)acc < s)
      acc ^= (u64)s;
    MIX(h, (u32)acc);
    MIX(h, (u32)(s >> 32));
  }
  for (i = 0; i < 100; i++) {
    u64 p = (u64)(u32)(x >> 7) * (u64)(u32)x;
    MIX(h, (u32)(p >> 32) + (u32)p);
    x = xorshift(x + p);
  }
  return h;
}
