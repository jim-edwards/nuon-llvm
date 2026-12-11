/*
 * Sorting 600 integers three ways: insertion sort, Shell sort and a
 * recursive quicksort. Compares, swaps, data-dependent branches.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT 2192aba7 */

#define N 600
static s32 src[N], work[N];

void perf_setup(void)
{
  int i;
  u32 x = 7;
  for (i = 0; i < N; i++) {
    x = x * 69069u + 1u;
    src[i] = (s32)(x >> 8) - (1 << 23);
  }
}

static void insertion(s32 *v, int n)
{
  int i, j;
  for (i = 1; i < n; i++) {
    s32 t = v[i];
    for (j = i; j > 0 && v[j - 1] > t; j--)
      v[j] = v[j - 1];
    v[j] = t;
  }
}

static void shell(s32 *v, int n)
{
  int gap, i, j;
  for (gap = n / 2; gap > 0; gap /= 2)
    for (i = gap; i < n; i++) {
      s32 t = v[i];
      for (j = i; j >= gap && v[j - gap] > t; j -= gap)
        v[j] = v[j - gap];
      v[j] = t;
    }
}

static void quick(s32 *v, int lo, int hi)
{
  while (lo < hi) {
    s32 p = v[(lo + hi) / 2];
    int i = lo, j = hi;
    while (i <= j) {
      while (v[i] < p) i++;
      while (v[j] > p) j--;
      if (i <= j) {
        s32 t = v[i];
        v[i] = v[j];
        v[j] = t;
        i++;
        j--;
      }
    }
    if (j - lo < hi - i) {
      quick(v, lo, j);
      lo = i;
    } else {
      quick(v, i, hi);
      hi = j;
    }
  }
}

static u32 check(const s32 *v, int n)
{
  u32 h = HASH0;
  int i;
  for (i = 0; i < n; i++)
    MIX(h, v[i] + (i > 0 && v[i - 1] > v[i] ? 0x1000000 : 0));
  return h;
}

static void copy(void)
{
  int i;
  for (i = 0; i < N; i++)
    work[i] = src[i];
}

u32 perf_run(void)
{
  u32 h = HASH0;
  copy();
  insertion(work, 200);
  MIX(h, check(work, 200));
  copy();
  shell(work, N);
  MIX(h, check(work, N));
  copy();
  quick(work, 0, N - 1);
  MIX(h, check(work, N));
  return h;
}
