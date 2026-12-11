/*
 * Calls and recursion: Fibonacci, Ackermann, the eight queens and a binary
 * tree walk. Prologues, epilogues and argument passing.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT 389a8e78 */

void perf_setup(void) {}

static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

static int ack(int m, int n)
{
  if (m == 0)
    return n + 1;
  if (n == 0)
    return ack(m - 1, 1);
  return ack(m - 1, ack(m, n - 1));
}

static int cols[8];

static int safe(int row, int col)
{
  int r;
  for (r = 0; r < row; r++) {
    int c = cols[r];
    if (c == col || c - col == r - row || c - col == row - r)
      return 0;
  }
  return 1;
}

static int queens(int row)
{
  int col, n = 0;
  if (row == 8)
    return 1;
  for (col = 0; col < 8; col++)
    if (safe(row, col)) {
      cols[row] = col;
      n += queens(row + 1);
    }
  return n;
}

static u32 tree(int depth, u32 v, int a, int b, int c)
{
  if (depth == 0)
    return v ^ (u32)(a + b * c);
  return tree(depth - 1, v * 3 + 1, b, c, a) + tree(depth - 1, v * 5 + 2, c, a, b);
}

u32 perf_run(void)
{
  u32 h = HASH0;
  MIX(h, fib(OPAQUE(17)));
  MIX(h, ack(2, OPAQUE(9)));
  MIX(h, queens(OPAQUE(0)));
  MIX(h, tree(OPAQUE(9), 1, 2, 3, 4));
  return h;
}
