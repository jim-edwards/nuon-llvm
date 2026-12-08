/*
 * cctest: control flow, calls, the stack and GNU C extensions.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <setjmp.h>
#include <stdarg.h>
#include "cctest.h"

static int dense(int x) {
  switch (x) {
  case 0: return 11;
  case 1: return 22;
  case 2: return 33;
  case 3:
  case 4: return 44;
  case 5: return x * 5;
  case 6: x += 100; /* fall through */
  case 7: return x + 7;
  case 8: return -8;
  case 9: return 99;
  case 10: return 1010;
  case 11: return 1111;
  default: return -1;
  }
}

static int sparse(u32 x) {
  switch (x) {
  case 1: return 1;
  case 100: return 2;
  case 1000: return 3;
  case 0x10000: return 4;
  case 0x7fffffff: return 5;
  case 0x80000000u: return 6;
  case 0xffffffffu: return 7;
  default: return 0;
  }
}

static int chars(char c) {
  switch (c) {
  case 'a': case 'e': case 'i': case 'o': case 'u': return 1;
  case '0': case '1': case '2': case '3': case '4':
  case '5': case '6': case '7': case '8': case '9': return 2;
  case ' ': case '\t': case '\n': return 3;
  case -1: return 4;
  default: return 0;
  }
}

TEST(t_switch) {
  u32 h = HASH0;
  int i;
  static const u32 keys[] = {0, 1, 2, 100, 999, 1000, 0x10000, 0x7fffffff,
                             0x80000000u, 0xfffffffeu, 0xffffffffu};
  for (i = -3; i < 15; i++)
    h = mix(h, (u32)dense(opaques(i)));
  for (i = 0; i < 11; i++)
    h = mix(h, (u32)sparse(opaque(keys[i])));
  for (i = -1; i < 128; i++)
    h = mix(h, (u32)chars((char)opaques(i)));
  return h;
}

TEST(t_loops) {
  u32 h = HASH0;
  int i, j, n = opaques(37);
  unsigned u;
  for (i = 0; i < n; i++) {
    if (i % 5 == 3)
      continue;
    if (i > 30)
      break;
    h = mix(h, (u32)i);
  }
  i = 0;
  while (i < n * 2)
    i += 3;
  h = mix(h, (u32)i);
  i = 100;
  do {
    i -= 7;
    h = mix(h, (u32)i);
  } while (i > 0);
  for (i = 0; i < 10; i++)
    for (j = i; j < 10; j++) {
      if (j == 7)
        break;
      h = mix(h, (u32)(i * 16 + j));
    }
  for (u = 10; u-- > 0;)
    h = mix(h, u);
  for (i = n, j = 0; i > j; i--, j += 2)
    h = mix(h, (u32)(i - j));
  /* A loop whose trip count is a value the compiler cannot see. */
  for (u = 0, i = 0; u < opaque(1000); u++)
    i += (int)(u & 7) - 3;
  h = mix(h, (u32)i);
  return h;
}

TEST(t_goto) {
  u32 h = HASH0;
  int i = 0, j;
again:
  h = mix(h, (u32)i);
  if (++i < 10)
    goto again;
  for (i = 0; i < 5; i++) {
    for (j = 0; j < 5; j++) {
      if (i * j == 6)
        goto out;
      h = mix(h, (u32)(i ^ j));
    }
  }
out:
  h = mix(h, (u32)(i * 10 + j));
  i = opaques(3);
  if (i == 3)
    goto three;
  h = mix(h, 0xdead);
three:
  h = mix(h, (u32)(i < 0 ? -i : i));
  return h;
}

static u32 fib(u32 n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

static u32 ackermann(u32 m, u32 n) {
  if (m == 0)
    return n + 1;
  if (n == 0)
    return ackermann(m - 1, 1);
  return ackermann(m - 1, ackermann(m, n - 1));
}

static int is_odd(unsigned n);
static int is_even(unsigned n) { return n == 0 ? 1 : is_odd(n - 1); }
static int is_odd(unsigned n) { return n == 0 ? 0 : is_even(n - 1); }

static void hanoi(int n, int from, int to, int via, u32 *h) {
  if (!n)
    return;
  hanoi(n - 1, from, via, to, h);
  *h = mix(*h, (u32)(from * 4 + to));
  hanoi(n - 1, via, to, from, h);
}

TEST(t_recursion) {
  u32 h = HASH0;
  unsigned i;
  for (i = 0; i < 20; i++)
    h = mix(h, fib(opaque(i)));
  h = mix(h, ackermann(2, opaque(3)));
  h = mix(h, ackermann(opaque(3), 3));
  for (i = 0; i < 50; i += 7)
    h = mix(h, (u32)is_even(i) | (u32)is_odd(i) << 1);
  hanoi(opaques(7), 1, 3, 2, &h);
  return h;
}

static int sum_ints(int n, ...) {
  va_list ap;
  int s = 0;
  va_start(ap, n);
  while (n--)
    s += va_arg(ap, int);
  va_end(ap);
  return s;
}

/* A format: i int, l long long, d double, s string, c char. */
static u32 sum_fmt(u32 h, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  for (; *fmt; fmt++)
    switch (*fmt) {
    case 'i': h = mix(h, (u32)va_arg(ap, int)); break;
    case 'l': h = mix64(h, (u64)va_arg(ap, long long)); break;
    case 'd': h = mixd(h, va_arg(ap, double)); break;
    case 's': h = mixs(h, va_arg(ap, const char *)); break;
    case 'c': h = mix(h, (u32)(char)va_arg(ap, int)); break;
    }
  va_end(ap);
  return h;
}

static u32 forward(u32 h, const char *fmt, va_list ap) {
  for (; *fmt; fmt++)
    h = mix(h, *fmt == 'i' ? (u32)va_arg(ap, int) : (u32)va_arg(ap, double));
  return h;
}

static u32 via_valist(u32 h, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  h = forward(h, fmt, ap);
  va_end(ap);
  return h;
}

TEST(t_varargs) {
  u32 h = HASH0;
  h = mix(h, (u32)sum_ints(0));
  h = mix(h, (u32)sum_ints(3, 1, 2, 3));
  h = mix(h, (u32)sum_ints(12, 1, -2, 3, -4, 5, -6, 7, -8, 9, -10, 11, -12));
  h = sum_fmt(h, "idlsc", 7, 2.5, 0x1234567890LL, "text", 'q');
  h = sum_fmt(h, "dddii", 0.1, -1e10, 3.0, -1, 2);
  h = sum_fmt(h, "lillil", -1LL, 5, 1LL << 40, 3LL, 9, -(1LL << 50));
  h = via_valist(h, "iiddi", 1, 2, 3.5, -4.5, 5);
  return h;
}

/* More arguments than registers, of mixed types. */
static s64 many(int a, char b, short c, long long d, int e, double f, int g,
                float h, int i, int j, int k, long long l, int m, char n,
                double o, int p) {
  return a + b + c + d + e + (s64)(f * 8) + g + (s64)(h * 8) + i + j + k +
         l + m + n + (s64)(o * 16) + p;
}

struct three {
  int x, y, z;
};

static int many_structs(struct three a, int b, struct three c, int d,
                        struct three e, struct three f, int g) {
  return a.x * b + c.y * d + e.z * g + f.x - f.y + f.z;
}

TEST(t_manyargs) {
  u32 h = HASH0;
  struct three a, c, e, f;
  int i;
  for (i = 0; i < 8; i++) {
    h = mix64(h, (u64)many(i, (char)(i + 1), (short)(i * -3), (s64)i << 33,
                           i * 5, i * 0.5, -i, i * 0.25f, 9, 10, 11,
                           -((s64)i << 40), 13, 'n', i * 1.0625, i + 100));
  }
  a.x = 1; a.y = 2; a.z = 3;
  c.x = 4; c.y = 5; c.z = 6;
  e.x = 7; e.y = 8; e.z = 9;
  f.x = 10; f.y = 11; f.z = 12;
  h = mix(h, (u32)many_structs(a, opaques(2), c, 3, e, f, 4));
  return h;
}

static jmp_buf env;
static int depth;

static void dive(int n) {
  int local[8], i;
  for (i = 0; i < 8; i++)
    local[i] = n * i;
  depth = n;
  if (n == opaques(6))
    longjmp(env, local[3] + 1);
  dive(n + 1);
}

/* What changes between setjmp and longjmp lives in statics. */
static u32 jh;
static int jcount;

TEST(t_setjmp) {
  int r;
  jh = HASH0;
  jcount = 0;
  r = setjmp(env);
  jh = mix(jh, (u32)r);
  if (r == 0) {
    jcount++;
    dive(0);
  } else if (jcount < 3) {
    jcount++;
    longjmp(env, 100 + jcount);
  }
  jh = mix(jh, (u32)jcount);
  return mix(jh, (u32)depth);
}

static int counter(void) {
  static int n = 10;
  return n++;
}

static int initialized[5] = {1, 2, 3};
static const char *const strings[] = {"one", "two", "three"};
static int zeroed[7];
static struct {
  char tag;
  int value;
  const char *name;
} records[] = {{'a', 1, "first"}, {'b', -2, "second"}};
int cctest_global = 0x5150;
static u32 *ptr_to_static = (u32 *)&cctest_global;

TEST(t_static) {
  u32 h = HASH0;
  int i;
  for (i = 0; i < 5; i++)
    h = mix(h, (u32)counter());
  for (i = 0; i < 5; i++)
    h = mix(h, (u32)initialized[i]);
  for (i = 0; i < 7; i++)
    h = mix(h, (u32)zeroed[i]);
  for (i = 0; i < 3; i++)
    h = mixs(h, strings[i]);
  for (i = 0; i < 2; i++) {
    h = mix(h, (u32)records[i].tag ^ (u32)records[i].value);
    h = mixs(h, records[i].name);
  }
  initialized[4] += 7;
  h = mix(h, (u32)initialized[4]);
  h = mix(h, *ptr_to_static);
  return h;
}

TEST(t_volatile) {
  u32 h = HASH0;
  volatile u32 v = 0;
  volatile u8 bytes[4];
  int i;
  for (i = 0; i < 100; i++)
    v += (u32)i;
  h = mix(h, v);
  for (i = 0; i < 4; i++)
    bytes[i] = (u8)(i * 17);
  bytes[2] ^= 0xff;
  for (i = 0; i < 4; i++)
    h = mix(h, bytes[i]);
  v = 5;
  v = v * v;
  v++;
  h = mix(h, v);
  return h;
}

static u32 use_alloca(unsigned n) {
  u32 *buf = (u32 *)__builtin_alloca(n * sizeof(u32));
  u32 h = HASH0;
  unsigned i;
  for (i = 0; i < n; i++)
    buf[i] = i * i + n;
  for (i = n; i-- > 0;)
    h = mix(h, buf[i]);
  return h;
}

static u32 use_vla(unsigned n) {
  char vla[n + 1];
  unsigned i;
  u32 h = HASH0;
  for (i = 0; i < n; i++)
    vla[i] = (char)('A' + i % 26);
  vla[n] = 0;
  h = mixs(h, vla);
  return mix(h, sizeof vla);
}

TEST(t_alloca) {
  u32 h = HASH0;
  unsigned i;
  for (i = 1; i < 40; i += 6) {
    h = mix(h, use_alloca(opaque(i)));
    h = mix(h, use_vla(opaque(i * 2)));
  }
  return h;
}

/* GNU extensions both compilers have. */
#define MAX(a, b)                                                             \
  ({                                                                          \
    __typeof__(a) _a = (a);                                                   \
    __typeof__(b) _b = (b);                                                   \
    _a > _b ? _a : _b;                                                        \
  })

static int computed_goto(int n) {
  static void *labels[] = {&&l0, &&l1, &&l2};
  int acc = 0;
  while (n > 0) {
    goto *labels[n % 3];
  l0:
    acc += 1;
    n -= 1;
    continue;
  l1:
    acc *= 3;
    n -= 2;
    continue;
  l2:
    acc -= 5;
    n -= 4;
  }
  return acc;
}

TEST(t_gnu) {
  u32 h = HASH0;
  int i, a = opaques(5), b = opaques(9);
  struct three t = {.y = 7, .x = 3};
  int arr[6] = {[2] = 20, [4] = 40};
  h = mix(h, (u32)MAX(a, b));
  h = mix(h, (u32)MAX(a++, b - 10));
  h = mix(h, (u32)a);
  for (i = 0; i < 20; i++)
    h = mix(h, (u32)computed_goto(opaques(i)));
  h = mix(h, (u32)t.x | (u32)t.y << 8 | (u32)t.z << 16);
  for (i = 0; i < 6; i++)
    h = mix(h, (u32)arr[i]);
  h = mix(h, (u32)((struct three){1, 2, 3}).y);
  h = mix(h, (u32)(a ?: 77) | (u32)(v_zero ?: 66) << 8);
  h = mix(h, (u32)__alignof__(double) | (u32)__alignof__(struct three) << 8);
  return h;
}

/* A frame bigger than the short offsets reach. */
static u32 big_frame(unsigned seed) {
  volatile u32 big[3000];
  u32 h = HASH0;
  unsigned i;
  for (i = 0; i < 3000; i++)
    big[i] = seed * i;
  for (i = 0; i < 3000; i += 97)
    h = mix(h, big[i] ^ big[2999 - i]);
  return h;
}

static u32 deep(unsigned n) {
  char pad[64];
  unsigned i;
  for (i = 0; i < 64; i++)
    pad[i] = (char)(n + i);
  if (n == 0)
    return (u32)pad[5];
  return deep(n - 1) * 31 + (u32)pad[n & 63];
}

TEST(t_bigframe) {
  u32 h = HASH0;
  h = mix(h, big_frame(opaque(7)));
  h = mix(h, deep(opaque(200)));
  return h;
}
