/*
 * Reading a bit stream: a bit reader with a refilled word buffer, and
 * decoding Exp-Golomb and a canonical prefix code from it, as media decoders
 * do.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT 93548dc4 */

static u8 stream[3072];

struct reader {
  const u8 *p, *end;
  u32 bits;
  int count;
};

void perf_setup(void)
{
  int i;
  u32 x = 5;
  for (i = 0; i < (int)sizeof(stream); i++) {
    x = x * 1103515245u + 12345u;
    stream[i] = (u8)((x >> 16) & (x >> 24));
  }
}

static u32 get_bits(struct reader *r, int n)
{
  u32 v;
  while (r->count < n) {
    r->bits = (r->bits << 8) | (r->p < r->end ? *r->p++ : 0);
    r->count += 8;
  }
  r->count -= n;
  v = (r->bits >> r->count) & ((1u << n) - 1);
  return v;
}

static u32 exp_golomb(struct reader *r)
{
  int zeros = 0;
  while (zeros < 16 && get_bits(r, 1) == 0)
    zeros++;
  return ((1u << zeros) - 1) + (zeros ? get_bits(r, zeros) : 0);
}

/* 0 -> 0, 10 -> 1, 110 -> 2, 1110 x -> 3 + x, 1111 xxx -> 5 + xxx */
static int prefix(struct reader *r)
{
  if (!get_bits(r, 1)) return 0;
  if (!get_bits(r, 1)) return 1;
  if (!get_bits(r, 1)) return 2;
  if (!get_bits(r, 1)) return 3 + (int)get_bits(r, 1);
  return 5 + (int)get_bits(r, 3);
}

u32 perf_run(void)
{
  u32 h = HASH0;
  struct reader r;
  int i;
  r.p = stream;
  r.end = stream + sizeof(stream);
  r.bits = 0;
  r.count = 0;
  for (i = 0; i < 1500; i++)
    MIX(h, exp_golomb(&r));
  for (i = 0; i < 2500; i++)
    MIX(h, prefix(&r));
  return h;
}
