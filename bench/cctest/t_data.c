/*
 * cctest: structures, unions, bit-fields, arrays and pointers.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stddef.h>
#include "cctest.h"

struct small {
  char c;
};
struct pair {
  short a;
  int b;
};
struct mixed {
  char c;
  double d;
  short s;
  long long l;
  float f;
  char tail[3];
};
struct nested {
  struct pair p[3];
  struct mixed m;
  unsigned char bytes[5];
};

/* Layout must match mgcc's: sizes, alignment and member offsets. */
TEST(t_struct) {
  u32 h = HASH0;
  struct nested n, copy;
  int i;
  h = mix(h, sizeof(struct small));
  h = mix(h, sizeof(struct pair));
  h = mix(h, sizeof(struct mixed));
  h = mix(h, sizeof(struct nested));
  h = mix(h, offsetof(struct mixed, d));
  h = mix(h, offsetof(struct mixed, s));
  h = mix(h, offsetof(struct mixed, l));
  h = mix(h, offsetof(struct mixed, f));
  h = mix(h, offsetof(struct mixed, tail));
  h = mix(h, offsetof(struct nested, m));
  h = mix(h, offsetof(struct nested, bytes));
  h = mix(h, sizeof(long double));
  h = mix(h, sizeof(void *) | sizeof(long) << 8 | sizeof(short) << 16);
  for (i = 0; i < 3; i++) {
    n.p[i].a = (short)(i * 1000 - 1500);
    n.p[i].b = i * 0x10001 + v_one;
  }
  n.m.c = 'x';
  n.m.d = 2.5 + v_one;
  n.m.s = -3;
  n.m.l = 0x123456789LL * v_two;
  n.m.f = 0.25f;
  n.m.tail[0] = 1;
  n.m.tail[1] = 2;
  n.m.tail[2] = 3;
  for (i = 0; i < 5; i++)
    n.bytes[i] = (unsigned char)(i * 51);
  copy = n;
  copy.p[1].b += 5;
  for (i = 0; i < 3; i++)
    h = mix(h, (u32)copy.p[i].a ^ (u32)copy.p[i].b);
  h = mix(h, (u32)copy.m.c);
  h = mixd(h, copy.m.d);
  h = mix(h, (u32)copy.m.s);
  h = mix64(h, (u64)copy.m.l);
  h = mixf(h, copy.m.f);
  h = mixmem(h, copy.m.tail, 3);
  h = mixmem(h, copy.bytes, 5);
  h = mix(h, (u32)n.p[1].b);
  return h;
}

/* Structures passed and returned by value. */
struct v3 {
  float x, y, z;
};
struct big {
  int a[10];
  char name[6];
};

static struct v3 v3_add(struct v3 a, struct v3 b) {
  struct v3 r;
  r.x = a.x + b.x;
  r.y = a.y + b.y;
  r.z = a.z + b.z;
  return r;
}

static struct pair pair_swap(struct pair p) {
  struct pair r;
  r.a = (short)p.b;
  r.b = p.a;
  return r;
}

static struct small small_inc(struct small s) {
  s.c++;
  return s;
}

static struct big big_fill(int seed, struct big b) {
  int i;
  for (i = 0; i < 10; i++)
    b.a[i] += seed * i;
  b.name[0] = (char)('A' + seed);
  return b;
}

static int big_sum(struct big b, int k, struct pair p, double d) {
  int i, s = k + p.a + p.b + (int)d;
  for (i = 0; i < 10; i++)
    s += b.a[i];
  return s + b.name[0];
}

TEST(t_struct_pass) {
  u32 h = HASH0;
  struct v3 a, b, c;
  struct pair p;
  struct small s;
  struct big bg;
  int i;
  a.x = 1.0f;
  a.y = -2.0f;
  a.z = 0.5f;
  b.x = 10.0f;
  b.y = 20.0f;
  b.z = 30.0f;
  c = v3_add(v3_add(a, b), a);
  h = mixf(h, c.x);
  h = mixf(h, c.y);
  h = mixf(h, c.z);
  p.a = 7;
  p.b = 0x12345;
  p = pair_swap(p);
  h = mix(h, (u32)p.a ^ (u32)p.b << 8);
  s.c = 'a';
  for (i = 0; i < 5; i++)
    s = small_inc(s);
  h = mix(h, (u32)s.c);
  for (i = 0; i < 10; i++)
    bg.a[i] = i * i;
  for (i = 0; i < 6; i++)
    bg.name[i] = 0;
  bg = big_fill(3, bg);
  h = mix(h, (u32)big_sum(bg, 5, p, 2.75));
  h = mixmem(h, bg.name, 6);
  return h;
}

union word {
  u32 w;
  u16 h[2];
  u8 b[4];
  float f;
};

union value {
  double d;
  long long l;
  struct {
    u32 hi, lo;
  } parts;
};

TEST(t_union) {
  u32 h = HASH0;
  union word w;
  union value v;
  w.w = opaque(0x11223344);
  h = mix(h, w.h[0]);
  h = mix(h, w.h[1]);
  h = mix(h, w.b[0] | w.b[3] << 8);
  w.b[1] = 0xff;
  h = mix(h, w.w);
  w.f = 1.0f;
  h = mix(h, w.w);
  v.d = -2.0;
  h = mix(h, v.parts.hi);
  h = mix(h, v.parts.lo);
  v.l = 0x0123456789abcdefLL;
  h = mix(h, v.parts.hi ^ v.parts.lo);
  h = mix(h, sizeof(union word) | sizeof(union value) << 8);
  return h;
}

struct flags {
  unsigned a : 1;
  unsigned b : 3;
  signed c : 5;
  unsigned d : 7;
  int e : 16;
  unsigned f : 32;
  unsigned char g : 4;
  unsigned short h : 9;
};

TEST(t_bitfield) {
  u32 h = HASH0;
  struct flags f;
  union {
    struct flags f;
    u32 w[4];
  } u;
  int i;
  h = mix(h, sizeof(struct flags));
  for (i = 0; i < 4; i++)
    u.w[i] = 0;
  for (i = 0; i < 40; i++) {
    f.a = (unsigned)i;
    f.b = (unsigned)(i * 3);
    f.c = i - 20;
    f.d = (unsigned)(i * 37);
    f.e = i * -1234;
    f.f = (unsigned)i * 0x9e3779b9u;
    f.g = (unsigned char)(i * 5);
    f.h = (unsigned short)(i * 99);
    h = mix(h, f.a | f.b << 1 | (u32)(f.c & 31) << 4 | f.d << 9);
    h = mix(h, (u32)f.c);
    h = mix(h, (u32)f.e);
    h = mix(h, f.f ^ f.g ^ f.h << 4);
    f.d += f.b;
    f.c -= 3;
    h = mix(h, f.d ^ (u32)f.c << 8);
  }
  /* Where the fields sit in memory. */
  u.f.a = 1;
  u.f.c = -1;
  u.f.e = 0x1234;
  u.f.g = 0xa;
  u.f.h = 0x155;
  for (i = 0; i < 4; i++)
    h = mix(h, u.w[i]);
  return h;
}

static int grid[8][12];

TEST(t_array) {
  u32 h = HASH0;
  int i, j, k;
  short local[3][5][7];
  int *p;
  for (i = 0; i < 8; i++)
    for (j = 0; j < 12; j++)
      grid[i][j] = i * 100 + j * v_one;
  for (i = 0; i < 3; i++)
    for (j = 0; j < 5; j++)
      for (k = 0; k < 7; k++)
        local[i][j][k] = (short)(i * j - k);
  for (i = 1; i < 7; i++)
    for (j = 1; j < 11; j++)
      h = mix(h, (u32)(grid[i - 1][j] + grid[i + 1][j] + grid[i][j - 1] +
                       grid[i][j + 1] - 4 * grid[i][j]));
  for (i = 0; i < 3; i++)
    for (j = 0; j < 5; j++)
      for (k = 0; k < 7; k++)
        h = mix(h, (u32)local[i][j][k] ^ (u32)local[2 - i][4 - j][6 - k]);
  p = &grid[0][0];
  for (i = 0; i < 96; i += 7)
    h = mix(h, (u32)p[i]);
  h = mix(h, sizeof grid | sizeof local << 16);
  return h;
}

struct node {
  int value;
  struct node *next;
};

static int sum_list(const struct node *n) {
  int s = 0;
  for (; n; n = n->next)
    s += n->value;
  return s;
}

static void swap_ptr(int **a, int **b) {
  int *t = *a;
  *a = *b;
  *b = t;
}

TEST(t_pointer) {
  u32 h = HASH0;
  struct node nodes[10];
  int data[20], i;
  int *p = data, *q = data + 19, *end;
  char buf[16], *cp;
  for (i = 0; i < 20; i++)
    data[i] = i * i - 7;
  for (i = 0; i < 10; i++) {
    nodes[i].value = i * 3;
    nodes[i].next = i < 9 ? &nodes[i + 1] : 0;
  }
  h = mix(h, (u32)sum_list(nodes));
  nodes[4].next = &nodes[7];
  h = mix(h, (u32)sum_list(&nodes[1]));
  h = mix(h, (u32)(q - p));
  swap_ptr(&p, &q);
  h = mix(h, (u32)(*p - *q));
  h = mix(h, (u32)(p > q));
  end = data + 20;
  for (p = data; p < end; p += 3)
    h = mix(h, (u32)*p);
  for (p = data + 10, i = 0; i < 5; i++)
    h = mix(h, (u32)p[-i] ^ (u32)*(p + i));
  cp = buf;
  for (i = 0; i < 15; i++)
    *cp++ = (char)('a' + i);
  *cp = 0;
  h = mixs(h, buf + 3);
  h = mix(h, (u32)(cp - buf));
  return h;
}

typedef int (*binop)(int, int);
static int op_add(int a, int b) { return a + b; }
static int op_sub(int a, int b) { return a - b; }
static int op_mul(int a, int b) { return a * b; }
static int op_max(int a, int b) { return a > b ? a : b; }
static int apply(binop f, int a, int b) { return f(a, b); }

static binop pick(int i) {
  static const binop ops[] = {op_add, op_sub, op_mul, op_max};
  return ops[i & 3];
}

struct handler {
  const char *name;
  int (*fn)(int, int);
  int arg;
};

TEST(t_funcptr) {
  u32 h = HASH0;
  static const struct handler table[] = {
      {"add", op_add, 3}, {"sub", op_sub, 5}, {"mul", op_mul, 7}};
  int i, acc = 1;
  for (i = 0; i < 20; i++) {
    acc = apply(pick(i), acc, i + 1);
    h = mix(h, (u32)acc);
    acc &= 0xffff;
  }
  for (i = 0; i < 3; i++) {
    h = mixs(h, table[i].name);
    h = mix(h, (u32)table[i].fn(table[i].arg, 10));
    h = mix(h, (u32)(*table[i].fn)(i, table[i].arg));
  }
  h = mix(h, (u32)(pick(1) == op_sub) | (u32)(pick(2) != op_mul) << 1);
  return h;
}

/* String handling written out, not from the C library. */
static unsigned my_strlen(const char *s) {
  const char *p = s;
  while (*p)
    p++;
  return (unsigned)(p - s);
}

static int my_strcmp(const char *a, const char *b) {
  while (*a && *a == *b)
    a++, b++;
  return (unsigned char)*a - (unsigned char)*b;
}

static void my_reverse(char *s) {
  char *e = s + my_strlen(s) - 1;
  while (s < e) {
    char t = *s;
    *s++ = *e;
    *e-- = t;
  }
}

static int to_dec(char *out, int v) {
  char tmp[12];
  int n = 0, i, neg = v < 0;
  unsigned u = neg ? 0u - (unsigned)v : (unsigned)v;
  do {
    tmp[n++] = (char)('0' + u % 10);
    u /= 10;
  } while (u);
  i = 0;
  if (neg)
    out[i++] = '-';
  while (n)
    out[i++] = tmp[--n];
  out[i] = 0;
  return i;
}

TEST(t_string) {
  u32 h = HASH0;
  static const char *words[] = {"alpha", "beta", "gamma", "delta", "",
                                "epsilon", "zeta", "Alpha", "alphabet"};
  char buf[64];
  unsigned i, j;
  for (i = 0; i < 9; i++) {
    h = mix(h, my_strlen(words[i]));
    for (j = 0; j < 9; j++) {
      int c = my_strcmp(words[i], words[j]);
      h = mix(h, (u32)(c < 0 ? -1 : c > 0));
    }
  }
  for (i = 0; i < 10; i++) {
    int n = to_dec(buf, (int)(i * 123457u) - 500000);
    h = mix(h, (u32)n);
    my_reverse(buf);
    h = mixs(h, buf);
  }
  h = mixs(h, "multi\tline\nstring with \"quotes\" and \\ \x7f\001");
  h = mix(h, sizeof("abc") | sizeof(L"ab") << 8);
  h = mix(h, (u32)L'x' | (u32)'\377' << 16);
  return h;
}
