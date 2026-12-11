/*
 * Structures by value: passed to and returned from functions, copied and
 * compared field by field. A 2D vector and rectangle library.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT 6edf5c36 */

struct vec { s32 x, y; };
struct rect { struct vec min, max; };

void perf_setup(void) {}

static struct vec vadd(struct vec a, struct vec b)
{
  struct vec r;
  r.x = a.x + b.x;
  r.y = a.y + b.y;
  return r;
}

static struct vec vscale(struct vec a, s32 k)
{
  struct vec r;
  r.x = a.x * k >> 4;
  r.y = a.y * k >> 4;
  return r;
}

static s32 dot(struct vec a, struct vec b) { return a.x * b.x + a.y * b.y; }

static struct rect grow(struct rect r, struct vec p)
{
  if (p.x < r.min.x) r.min.x = p.x;
  if (p.y < r.min.y) r.min.y = p.y;
  if (p.x > r.max.x) r.max.x = p.x;
  if (p.y > r.max.y) r.max.y = p.y;
  return r;
}

static struct rect shift(struct rect r, struct vec d)
{
  r.min = vadd(r.min, d);
  return r;
}

static int overlap(struct rect a, struct rect b)
{
  return a.min.x <= b.max.x && b.min.x <= a.max.x &&
         a.min.y <= b.max.y && b.min.y <= a.max.y;
}

u32 perf_run(void)
{
  u32 h = HASH0;
  struct vec p, v, g;
  struct rect box, other;
  int i, hits = 0;
  p.x = 10; p.y = 20; v.x = 3; v.y = -2; g.x = 0; g.y = 1;
  /* Field by field: SDK release 2's compiler loses "box.min = p" here at
     -O1 and above (see the README's SDK bugs). */
  box.min.x = box.max.x = p.x;
  box.min.y = box.max.y = p.y;
  other.min.x = -50; other.min.y = -50; other.max.x = 50; other.max.y = 50;
  for (i = 0; i < 700; i++) {
    v = vadd(v, g);
    p = vadd(p, vscale(v, 15 + (i & 3)));
    if (p.y > 400) {
      v.y = -v.y;
      p.y = 400;
    }
    box = grow(box, p);
    hits += overlap(box, other);
    other = shift(other, g);
    MIX(h, dot(p, v));
  }
  MIX(h, hits);
  MIX(h, box.min.x + box.max.y);
  return h;
}
