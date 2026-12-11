/*
 * A particle system in 16.16 fixed point: arrays of structures updated with
 * gravity, bounces off the walls, ageing and respawning.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT 1fae50fc */

#define N 128
#define ONE 65536

struct particle {
  s32 x, y, vx, vy;
  s16 life;
  u8 colour, flags;
};
static struct particle ps[N];
static u32 seed;

static u32 rnd(void)
{
  seed = seed * 1103515245u + 12345u;
  return seed >> 16;
}

static void spawn(struct particle *p)
{
  p->x = (s32)(rnd() % 320) * ONE;
  p->y = (s32)(rnd() % 40) * ONE;
  p->vx = (s32)(rnd() % (4 * ONE)) - 2 * ONE;
  p->vy = -(s32)(rnd() % (3 * ONE));
  p->life = (s16)(50 + rnd() % 100);
  p->colour = (u8)rnd();
  p->flags = 0;
}

void perf_setup(void)
{
  int i;
  seed = 1;
  for (i = 0; i < N; i++)
    spawn(&ps[i]);
}

static void step(void)
{
  struct particle *p;
  for (p = ps; p < ps + N; p++) {
    p->vy += ONE / 8;
    p->x += p->vx;
    p->y += p->vy;
    if (p->x < 0) {
      p->x = -p->x;
      p->vx = -p->vx;
      p->flags |= 1;
    } else if (p->x >= 320 * ONE) {
      p->x = 2 * 320 * ONE - p->x;
      p->vx = -p->vx;
      p->flags |= 1;
    }
    if (p->y >= 200 * ONE) {
      p->y = 2 * 200 * ONE - p->y;
      p->vy = -(p->vy * 3 >> 2);
      p->flags |= 2;
    }
    if (--p->life <= 0)
      spawn(p);
  }
}

u32 perf_run(void)
{
  u32 h = HASH0;
  int i;
  for (i = 0; i < 40; i++)
    step();
  for (i = 0; i < N; i++) {
    MIX(h, ps[i].x >> 8);
    MIX(h, ps[i].y >> 8);
    MIX(h, ps[i].life + (ps[i].flags << 8) + (ps[i].colour << 16));
  }
  return h;
}
