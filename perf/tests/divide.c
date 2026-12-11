/*
 * Division and remainder by constants (which a compiler may turn into
 * multiplies and shifts) and by variables (library calls on the MPE).
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT 182c2040 */

void perf_setup(void) {}

u32 perf_run(void)
{
  u32 h = HASH0, x = 1;
  s32 sx;
  int i;
  for (i = 0; i < 800; i++) {
    x = x * 1103515245u + 12345u;
    sx = (s32)x >> 3;
    MIX(h, x / 10 + x % 10);
    MIX(h, x / 7 + x % 1000);
    MIX(h, (u32)(sx / 3 + sx % 5));
    MIX(h, x / 16 + (u32)(sx / 8));
  }
  for (i = 1; i < 300; i++) {
    x = x * 1103515245u + 12345u;
    MIX(h, x / (u32)i + x % (u32)(i + 3));
    MIX(h, (u32)((s32)x / -(i + 1)));
  }
  return h;
}
