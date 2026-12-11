/*
 * String handling written out: length, copy, compare, search, case folding
 * and number parsing and printing, over a text built at setup.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT db0002ab */

static char text[2048];
static char buf[2048];
static const char *words[] = {
  "alpha", "bravo", "charlie", "delta", "echo", "foxtrot", "golf", "hotel",
  "india", "juliet", "kilo", "lima", "mike", "november", "oscar", "papa"
};

void perf_setup(void)
{
  int i, n = 0;
  u32 x = 3;
  while (n < (int)sizeof(text) - 32) {
    const char *w;
    x = x * 1103515245u + 12345u;
    w = words[(x >> 16) & 15];
    while (*w)
      text[n++] = *w++;
    if ((x >> 8) & 1) {
      int v = (int)((x >> 20) & 4095);
      text[n++] = ' ';
      for (i = 1000; i > 0; i /= 10)
        text[n++] = (char)('0' + v / i % 10);
    }
    text[n++] = ' ';
  }
  text[n] = 0;
}

static int my_strlen(const char *s)
{
  const char *p = s;
  while (*p)
    p++;
  return p - s;
}

static char *my_strcpy(char *d, const char *s)
{
  char *r = d;
  while ((*d++ = *s++) != 0)
    ;
  return r;
}

static int my_strcmp(const char *a, const char *b)
{
  while (*a && *a == *b) {
    a++;
    b++;
  }
  return (u8)*a - (u8)*b;
}

static const char *my_strchr(const char *s, int c)
{
  for (; *s; s++)
    if (*s == c)
      return s;
  return 0;
}

static void upper(char *s)
{
  for (; *s; s++)
    if (*s >= 'a' && *s <= 'z')
      *s = (char)(*s - 'a' + 'A');
}

static u32 numbers(const char *s)
{
  u32 sum = 0;
  while (*s) {
    if (*s >= '0' && *s <= '9') {
      u32 v = 0;
      while (*s >= '0' && *s <= '9')
        v = v * 10 + (u32)(*s++ - '0');
      sum += v;
    } else
      s++;
  }
  return sum;
}

static int format(char *d, u32 v)
{
  char t[12];
  int n = 0, i;
  do {
    t[n++] = (char)('0' + v % 10);
    v /= 10;
  } while (v);
  for (i = 0; i < n; i++)
    d[i] = t[n - 1 - i];
  d[n] = 0;
  return n;
}

u32 perf_run(void)
{
  u32 h = HASH0;
  const char *p;
  int i, n;
  MIX(h, my_strlen(text));
  my_strcpy(buf, text);
  MIX(h, my_strcmp(buf, text));
  upper(buf);
  MIX(h, my_strcmp(buf, text) < 0);
  MIX(h, numbers(text));
  for (p = text, n = 0; (p = my_strchr(p, 'o')) != 0; p++)
    n++;
  MIX(h, n);
  for (i = 0, n = 0; i < 200; i++)
    n += format(buf + n, (u32)i * 7919u);
  MIX(h, my_strlen(buf));
  MIX(h, buf[n / 2]);
  return h;
}
