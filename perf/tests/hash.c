/*
 * An open-addressing hash table with string keys: hashing bytes, probing,
 * comparing strings, inserting and looking up.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT 4d42cc2b */

#define SLOTS 512
#define KEYS 300

struct slot {
  char key[12];
  s32 value;
  u8 used;
};
static struct slot table[SLOTS];
static char keys[KEYS][12];

void perf_setup(void)
{
  int i, j;
  u32 x = 17;
  for (i = 0; i < KEYS; i++) {
    int n = 4 + i % 6;
    for (j = 0; j < n; j++) {
      x = x * 1103515245u + 12345u;
      keys[i][j] = (char)('a' + (x >> 16) % 26);
    }
    keys[i][n] = 0;
  }
}

static u32 hash_str(const char *s)
{
  u32 h = 5381;
  while (*s)
    h = h * 33 + (u8)*s++;
  return h;
}

static int same(const char *a, const char *b)
{
  while (*a && *a == *b) {
    a++;
    b++;
  }
  return *a == *b;
}

static struct slot *find(const char *k, int insert)
{
  u32 i = hash_str(k) & (SLOTS - 1);
  for (;;) {
    struct slot *s = &table[i];
    if (!s->used) {
      if (!insert)
        return 0;
      for (i = 0; k[i]; i++)
        s->key[i] = k[i];
      s->key[i] = 0;
      s->used = 1;
      s->value = 0;
      return s;
    }
    if (same(s->key, k))
      return s;
    i = (i + 1) & (SLOTS - 1);
  }
}

u32 perf_run(void)
{
  u32 h = HASH0;
  int i, r;
  for (i = 0; i < SLOTS; i++)
    table[i].used = 0;
  for (r = 0; r < 3; r++)
    for (i = 0; i < KEYS; i++)
      find(keys[(i * 7 + r) % KEYS], 1)->value += i;
  for (i = 0; i < KEYS; i++) {
    struct slot *s = find(keys[i], 0);
    MIX(h, s ? s->value : -1);
  }
  MIX(h, find("zzzzzzzzzz", 0) != 0);
  return h;
}
