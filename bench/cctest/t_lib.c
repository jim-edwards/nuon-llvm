/*
 * cctest: calls into the SDK's C library.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * The library is the same in both builds, so these check how the compiler
 * calls it: argument passing (variadic ones too), return values, and
 * builtins the compiler may expand itself (memcpy, strlen, ...).
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cctest.h"

TEST(t_libc) {
  u32 h = HASH0;
  char a[64], b[64];
  int i;
  memset(a, 'x', sizeof a);
  a[63] = 0;
  h = mix(h, (u32)strlen(a));
  strcpy(b, "hello");
  strcat(b, ", world");
  h = mixs(h, b);
  h = mix(h, (u32)strlen(b));
  memcpy(a + 3, b, 5);
  h = mixmem(h, a, 12);
  memmove(a + 1, a, 20);
  h = mixmem(h, a, 24);
  h = mix(h, (u32)(strcmp("abc", "abd") < 0) | (u32)(strcmp("b", "a") > 0) << 1 |
                 (u32)(strncmp("abcx", "abcy", 3) == 0) << 2 |
                 (u32)(memcmp(a, a + 1, 1) == 0) << 3);
  h = mixs(h, strchr(b, 'w'));
  h = mixs(h, strrchr(b, 'o'));
  h = mixs(h, strstr(b, "lo, "));
  h = mix(h, (u32)atoi("-12345"));
  h = mix(h, (u32)strtol("0x7fff", 0, 16));
  h = mix(h, (u32)strtoul("777", 0, 8));
  h = mix(h, (u32)abs(-42) | (u32)labs(-7L) << 8);
  for (i = 0; i < 16; i++) {
    /* Small copies the compiler may do inline. */
    struct {
      char c[7];
    } s1, s2;
    memset(&s1, i, sizeof s1);
    s2 = s1;
    h = mixmem(h, &s2, sizeof s2);
  }
  return h;
}

TEST(t_sprintf) {
  u32 h = HASH0;
  char buf[128];
  int n;
  n = sprintf(buf, "%d %u %x %X %o %c %s", -42, 42u, 0xbeefu, 0xcafeu, 8u,
              'z', "str");
  h = mix(h, (u32)n);
  h = mixs(h, buf);
  n = sprintf(buf, "[%5d|%-5d|%05d|%+d|% d]", 42, 42, 42, 42, 42);
  h = mix(h, (u32)n);
  h = mixs(h, buf);
  n = sprintf(buf, "%ld %lu %hd %hu", -100000L, 100000UL, (short)-5,
              (unsigned short)65535);
  h = mixs(h, buf);
  n = sprintf(buf, "%.3s|%10.2s|%-6s|", "abcdef", "xyz", "q");
  h = mixs(h, buf);
  n = sprintf(buf, "%f %.2f %e %g", 3.25, -0.125, 12345.678, 0.0001);
  h = mixs(h, buf);
  n = sprintf(buf, "%d%%", 100);
  h = mixs(h, buf);
  return h;
}

static int cmp_int(const void *a, const void *b) {
  int x = *(const int *)a, y = *(const int *)b;
  return x < y ? -1 : x > y;
}

struct rec {
  char name[8];
  short key;
};

static int cmp_rec(const void *a, const void *b) {
  const struct rec *x = (const struct rec *)a, *y = (const struct rec *)b;
  if (x->key != y->key)
    return x->key - y->key;
  return strcmp(x->name, y->name);
}

TEST(t_qsort) {
  u32 h = HASH0, state = 5;
  int v[100], i;
  struct rec r[20];
  for (i = 0; i < 100; i++)
    v[i] = (int)(rnd(&state) % 1000) - 500;
  qsort(v, 100, sizeof v[0], cmp_int);
  for (i = 0; i < 100; i++)
    h = mix(h, (u32)v[i]);
  for (i = 0; i < 20; i++) {
    sprintf(r[i].name, "r%d", (int)(rnd(&state) % 100));
    r[i].key = (short)(rnd(&state) % 5);
  }
  qsort(r, 20, sizeof r[0], cmp_rec);
  for (i = 0; i < 20; i++) {
    h = mixs(h, r[i].name);
    h = mix(h, (u32)r[i].key);
  }
  {
    int key = v[37], *found =
                         (int *)bsearch(&key, v, 100, sizeof v[0], cmp_int);
    h = mix(h, (u32)(found != 0 && *found == key));
  }
  return h;
}

TEST(t_ctype) {
  u32 h = HASH0;
  int c;
  for (c = 0; c < 128; c++) {
    int ci = opaques(c);
    h = mix(h, (u32)(!!isalpha(ci)) | (u32)(!!isdigit(ci)) << 1 |
                   (u32)(!!isspace(ci)) << 2 | (u32)(!!isupper(ci)) << 3 |
                   (u32)(!!islower(ci)) << 4 | (u32)(!!isalnum(ci)) << 5 |
                   (u32)(!!ispunct(ci)) << 6 | (u32)(!!isxdigit(ci)) << 7 |
                   (u32)(!!iscntrl(ci)) << 8);
    h = mix(h, (u32)toupper(ci) | (u32)tolower(ci) << 8);
  }
  return h;
}
