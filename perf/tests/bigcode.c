/*
 * A frame of a game-like program: a loop calling a dozen different
 * routines, whose code together is about the size of MPE 3's 4 KB
 * instruction cache. How compact the code is, and where it lands, decides
 * how often the cache misses.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT faebc255 */

static u32 state[64];

void perf_setup(void)
{
  int i;
  for (i = 0; i < 64; i++)
    state[i] = (u32)i * 2654435761u;
}

/* Each routine mixes a few state words with its own constants, with
   branches and loads and stores: different code for each instance. */
#define ROUTINE(n, a, b, c, d)                                         \
  static u32 routine##n(u32 *s, u32 x)                                 \
  {                                                                    \
    u32 t = s[a] ^ x, u = s[b] + (x >> (a & 7)), v = s[c] * (d | 1);   \
    int i;                                                             \
    if (t & (1u << (b & 31)))                                          \
      u += t >> 3;                                                     \
    else                                                               \
      u ^= t << 5;                                                     \
    for (i = 0; i < 3; i++) {                                          \
      v = (v << 7 | v >> 25) + u;                                      \
      u ^= v * 0x9e37u + (u32)(a * i);                                 \
      if (v > 0x80000000u + (u32)d * 0x10000u)                         \
        t -= u;                                                        \
      else                                                             \
        t += v >> (c & 15);                                            \
    }                                                                  \
    s[a] = t + (u32)d;                                                 \
    s[b] = u ^ (u32)(c * 0x1234);                                      \
    s[c] = v + s[d & 63];                                              \
    s[d & 63] ^= (t >> 11) + (u << 3) + (v >> (b & 7));                \
    switch ((t ^ u) & 3) {                                             \
    case 0: s[(a + 1) & 63] += u; break;                               \
    case 1: s[(b + 2) & 63] -= v; break;                               \
    case 2: s[(c + 3) & 63] ^= t; break;                               \
    default: s[(d + 4) & 63] += x; break;                              \
    }                                                                  \
    return t ^ u ^ v;                                                  \
  }

ROUTINE(0, 1, 7, 13, 21)
ROUTINE(1, 2, 9, 30, 44)
ROUTINE(2, 5, 11, 17, 57)
ROUTINE(3, 8, 23, 41, 3)
ROUTINE(4, 12, 19, 27, 38)
ROUTINE(5, 14, 33, 49, 60)
ROUTINE(6, 16, 25, 35, 50)
ROUTINE(7, 20, 29, 47, 6)
ROUTINE(8, 22, 39, 55, 10)
ROUTINE(9, 24, 31, 43, 62)
ROUTINE(10, 26, 37, 53, 15)
ROUTINE(11, 28, 45, 59, 18)
ROUTINE(12, 32, 51, 61, 0)
ROUTINE(13, 34, 4, 46, 29)
ROUTINE(14, 36, 58, 11, 40)
ROUTINE(15, 42, 6, 63, 23)

static u32 frame(u32 x)
{
  x = routine0(state, x);
  x = routine1(state, x);
  x = routine2(state, x);
  x = routine3(state, x);
  x = routine4(state, x);
  x = routine5(state, x);
  x = routine6(state, x);
  x = routine7(state, x);
  x = routine8(state, x);
  x = routine9(state, x);
  x = routine10(state, x);
  x = routine11(state, x);
  x = routine12(state, x);
  x = routine13(state, x);
  x = routine14(state, x);
  x = routine15(state, x);
  return x;
}

u32 perf_run(void)
{
  u32 h = HASH0, x = 1;
  int i;
  for (i = 0; i < 120; i++) {
    x = frame(x + (u32)i);
    MIX(h, x);
  }
  for (i = 0; i < 64; i++)
    MIX(h, state[i]);
  return h;
}
