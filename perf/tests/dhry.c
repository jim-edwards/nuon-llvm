/*
 * An integer mix in the spirit of Dhrystone (not Dhrystone itself):
 * records, enumerations, string copies and compares, and many small calls.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT 3b6fb04d */

enum colour { RED, GREEN, BLUE, BLACK };

struct item {
  struct item *next;
  enum colour colour;
  s32 number;
  char label[24];
};

static struct item items[4];
static s32 glob;
static char buf1[32], buf2[32];
static s32 arr[64], arr2[48][48];

void perf_setup(void)
{
  int j, i;
  for (j = 0; j < 4; j++) {
    items[j].next = &items[(j + 1) & 3];
    items[j].number = j;
    for (i = 0; i < 20; i++)
      items[j].label[i] = (char)('A' + (j + i) % 26);
    items[j].label[20] = 0;
  }
}

static enum colour pick(s32 n)
{
  return n % 4 == 0 ? RED : n % 4 == 1 ? GREEN : n % 4 == 2 ? BLUE : BLACK;
}

static void copy(char *d, const char *s)
{
  while ((*d++ = *s++) != 0)
    ;
}

static int compare(const char *a, const char *b)
{
  while (*a == *b && *a) {
    a++;
    b++;
  }
  return *a - *b;
}

static s32 proc(struct item *it, s32 k)
{
  int i;
  s32 s = 0;
  it->number = (it->number * 3 + k) & 0xffff;
  it->colour = pick(it->number);
  for (i = 0; it->label[i]; i++)
    s += it->label[i];
  if (it->colour == BLUE)
    s -= it->number;
  else if (it->colour == RED)
    s += k << 2;
  return s & 0xfff;
}

static void arrays(s32 a, s32 b)
{
  s32 loc = a + 5, i;
  arr[loc] = b;
  arr[loc + 1] = arr[loc];
  arr[loc + 30] = loc;
  for (i = loc; i <= loc + 1; ++i)
    arr2[loc][i] = loc;
  arr2[loc][loc - 1] += 1;
  arr2[loc + 20][loc] = arr[loc];
  glob = 5;
}

u32 perf_run(void)
{
  u32 h = HASH0;
  s32 i;
  for (i = 0; i < 400; i++) {
    struct item *it = &items[i & 3];
    s32 r = proc(it, i);
    glob += r;
    if (r & 1)
      copy(buf1, it->label);
    else
      copy(buf2, it->next->label);
    if (compare(buf1, buf2) > 0)
      glob ^= i;
    arrays(i & 15, r);
    MIX(h, r + glob);
  }
  MIX(h, arr2[8][8] + arr[20]);
  return h;
}
