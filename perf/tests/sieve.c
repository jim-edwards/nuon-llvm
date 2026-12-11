/*
 * The sieve of Eratosthenes on a byte array: byte loads and stores (which
 * the MPE does as read-modify-write of a word), strided loops.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT cb750db4 */

#define N 8192
static u8 flags[N];

void perf_setup(void) {}

u32 perf_run(void)
{
  u32 h = HASH0;
  int i, k, count, pass;
  for (pass = 0; pass < 3; pass++) {
    count = 0;
    for (i = 0; i < N; i++)
      flags[i] = 1;
    flags[0] = flags[1] = 0;
    for (i = 2; i * i < N; i++)
      if (flags[i])
        for (k = i * i; k < N; k += i)
          flags[k] = 0;
    for (i = 0; i < N; i++)
      if (flags[i]) {
        count++;
        if ((count & 63) == 0)
          MIX(h, i);
      }
    MIX(h, count + pass);
  }
  return h;
}
