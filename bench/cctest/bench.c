/*
 * cctest: benchmarks. Each does n units of work and returns a checksum of
 * its results, so a benchmark is a test too.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * The kernels are small programs of the kinds games and media code run:
 * integer mixes, sorting, lists, strings, fixed and floating point maths,
 * an interpreter, hashing. Each is written to be hard to fold away: inputs
 * come from the state left by the previous call.
 */
#include <stdlib.h>
#include <string.h>
#include "cctest.h"

/* Compiled a second time with CCTEST_ALT by the other compiler, the
   benchmarks are named alt_b_...: each build runs both copies. */
#ifdef CCTEST_ALT
#undef BENCH
#define BENCH(name) u32 alt_##name(u32 n)
#endif

/*---------------------------------------------------------------------------
 * An integer mix in the spirit of Dhrystone: records, strings, enums and
 * calls. Not Dhrystone itself.
 *-------------------------------------------------------------------------*/

enum colour { RED, GREEN, BLUE, BLACK };

struct item {
  struct item *next;
  enum colour colour;
  int number;
  char label[24];
};

static struct item items[4];
static int dh_glob;
static char dh_buf[32];

static enum colour pick_colour(int n) {
  return n % 4 == 0 ? RED : n % 4 == 1 ? GREEN : n % 4 == 2 ? BLUE : BLACK;
}

static int process(struct item *it, int k) {
  int i, s = 0;
  it->number = (it->number * 3 + k) & 0xffff;
  it->colour = pick_colour(it->number);
  for (i = 0; it->label[i]; i++)
    s += it->label[i];
  if (it->colour == BLUE)
    s -= it->number;
  else if (it->colour == RED)
    s += k << 2;
  return s & 0xfff;
}

static void label(struct item *it, int n) {
  int i;
  for (i = 0; i < 20; i++)
    it->label[i] = (char)('A' + (n + i) % 26);
  it->label[20] = 0;
}

BENCH(b_dhry) {
  u32 h = HASH0;
  u32 i;
  int j;
  for (j = 0; j < 4; j++) {
    items[j].next = &items[(j + 1) & 3];
    items[j].number = j;
    label(&items[j], j);
  }
  for (i = 0; i < n * 50; i++) {
    struct item *it = &items[i & 3];
    int r = process(it, (int)i);
    dh_glob += r;
    if (r & 1)
      memcpy(dh_buf, it->label, 21);
    else
      dh_buf[i % 20] = (char)('a' + it->colour);
    it->next->number ^= r;
    if (strcmp(dh_buf, it->next->label) > 0)
      label(it->next, r);
  }
  h = mix(h, (u32)dh_glob);
  h = mixs(h, dh_buf);
  return h;
}

/*---------------------------------------------------------------------------
 * Sieve of Eratosthenes.
 *-------------------------------------------------------------------------*/

#define SIEVE 8192
static u8 sieve[SIEVE];

BENCH(b_sieve) {
  u32 r, count = 0;
  for (r = 0; r < n; r++) {
    u32 i, k;
    count = 0;
    memset(sieve, 1, SIEVE);
    for (i = 2; i < SIEVE; i++)
      if (sieve[i]) {
        count++;
        for (k = i + i; k < SIEVE; k += i)
          sieve[k] = 0;
      }
  }
  return count;
}

/*---------------------------------------------------------------------------
 * Recursion: call and return overhead.
 *-------------------------------------------------------------------------*/

static u32 rfib(u32 x) { return x < 2 ? x : rfib(x - 1) + rfib(x - 2); }

BENCH(b_fib) {
  u32 r, s = 0;
  for (r = 0; r < n; r++)
    s += rfib(opaque(18));
  return s;
}

/*---------------------------------------------------------------------------
 * Integer matrix multiply.
 *-------------------------------------------------------------------------*/

#define MN 24
static s32 ma[MN][MN], mb[MN][MN], mc[MN][MN];

BENCH(b_matmul) {
  u32 r, h = HASH0;
  int i, j, k;
  for (i = 0; i < MN; i++)
    for (j = 0; j < MN; j++) {
      ma[i][j] = (i * 7 + j * 3) % 17 - 8;
      mb[i][j] = (i * 5 + j * 11) % 13 - 6;
    }
  for (r = 0; r < n; r++) {
    for (i = 0; i < MN; i++)
      for (j = 0; j < MN; j++) {
        s32 s = 0;
        for (k = 0; k < MN; k++)
          s += ma[i][k] * mb[k][j];
        mc[i][j] = s;
      }
    ma[r % MN][(r * 7) % MN] += mc[3][4] & 7;
  }
  for (i = 0; i < MN; i++)
    h = mix(h, (u32)mc[i][(i * 5) % MN]);
  return h;
}

/*---------------------------------------------------------------------------
 * CRC-32, bit by bit and by table.
 *-------------------------------------------------------------------------*/

static u32 crc_table[256];
static u8 crc_data[1024];

BENCH(b_crc32) {
  u32 r, i, c;
  int k;
  for (i = 0; i < 256; i++) {
    c = i;
    for (k = 0; k < 8; k++)
      c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
    crc_table[i] = c;
  }
  for (i = 0; i < sizeof crc_data; i++)
    crc_data[i] = (u8)(i * 31 + (i >> 3));
  c = 0;
  for (r = 0; r < n; r++) {
    c = ~c;
    for (i = 0; i < sizeof crc_data; i++)
      c = crc_table[(c ^ crc_data[i]) & 0xff] ^ (c >> 8);
    c = ~c;
    crc_data[r & 1023] ^= (u8)c;
  }
  return c;
}

/*---------------------------------------------------------------------------
 * Sorting: the library's qsort with a comparison function, and a sort
 * written out.
 *-------------------------------------------------------------------------*/

#define NSORT 600
static s32 sort_data[NSORT];

static int cmp_s32(const void *a, const void *b) {
  s32 x = *(const s32 *)a, y = *(const s32 *)b;
  return x < y ? -1 : x > y;
}

static void fill_sort(u32 seed) {
  int i;
  for (i = 0; i < NSORT; i++)
    sort_data[i] = (s32)(rnd(&seed) % 100000) - 50000;
}

BENCH(b_qsort) {
  u32 r, h = HASH0;
  for (r = 0; r < n; r++) {
    fill_sort(r + 1);
    qsort(sort_data, NSORT, sizeof(s32), cmp_s32);
    h = mix(h, (u32)sort_data[NSORT / 2]);
  }
  return h;
}

static void shell_sort(s32 *a, int len) {
  int gap, i, j;
  for (gap = len / 2; gap > 0; gap /= 2)
    for (i = gap; i < len; i++) {
      s32 t = a[i];
      for (j = i; j >= gap && a[j - gap] > t; j -= gap)
        a[j] = a[j - gap];
      a[j] = t;
    }
}

BENCH(b_sort) {
  u32 r, h = HASH0;
  for (r = 0; r < n; r++) {
    fill_sort(r + 7);
    shell_sort(sort_data, NSORT);
    h = mix(h, (u32)sort_data[NSORT / 3]);
  }
  return h;
}

/*---------------------------------------------------------------------------
 * Linked lists: build, reverse, walk, splice.
 *-------------------------------------------------------------------------*/

struct cell {
  struct cell *next;
  s32 value;
  s16 tag;
};

#define NCELL 500
static struct cell cells[NCELL];

static struct cell *reverse_list(struct cell *l) {
  struct cell *prev = 0;
  while (l) {
    struct cell *next = l->next;
    l->next = prev;
    prev = l;
    l = next;
  }
  return prev;
}

BENCH(b_list) {
  u32 r, h = HASH0;
  int i;
  struct cell *head;
  for (i = 0; i < NCELL; i++) {
    cells[i].next = i + 1 < NCELL ? &cells[i + 1] : 0;
    cells[i].value = i * 37 % 101;
    cells[i].tag = (s16)(i & 15);
  }
  head = &cells[0];
  for (r = 0; r < n * 4; r++) {
    struct cell *c, **pp;
    s32 sum = 0;
    head = reverse_list(head);
    for (c = head; c; c = c->next)
      sum += c->value * c->tag;
    /* Move every cell with this tag to the front. */
    for (pp = &head; *pp;) {
      c = *pp;
      if (c->tag == (s16)(r & 15) && c != head) {
        *pp = c->next;
        c->next = head;
        head = c;
      } else {
        pp = &c->next;
      }
    }
    h = mix(h, (u32)sum);
  }
  return h;
}

/*---------------------------------------------------------------------------
 * Strings handled byte by byte.
 *-------------------------------------------------------------------------*/

static const char text_src[] =
    "The NUON media processor runs four MPEs, each a VLIW core with its own "
    "local memory, and a games console or DVD player around them. ";

static unsigned count_words(const char *s) {
  unsigned n = 0;
  int in = 0;
  for (; *s; s++) {
    int sp = *s == ' ' || *s == ',' || *s == '.';
    if (!sp && !in)
      n++;
    in = !sp;
  }
  return n;
}

static void to_upper(char *d, const char *s) {
  while ((*d++ = (char)(*s >= 'a' && *s <= 'z' ? *s - 32 : *s)) != 0)
    s++;
}

BENCH(b_strops) {
  static char buf[256];
  u32 r, h = HASH0;
  for (r = 0; r < n * 4; r++) {
    unsigned i, len;
    to_upper(buf, text_src);
    len = (unsigned)strlen(buf);
    for (i = 0; i < len / 2; i++) {
      char t = buf[i];
      buf[i] = buf[len - 1 - i];
      buf[len - 1 - i] = t;
    }
    h = mix(h, count_words(buf) + len);
    h = mix(h, (u32)(strcmp(buf, text_src) > 0));
  }
  return mixs(h, buf);
}

/*---------------------------------------------------------------------------
 * Block copies: the library's memcpy and memset, and a word loop.
 *-------------------------------------------------------------------------*/

static u32 blk_a[512], blk_b[512];

BENCH(b_memcpy) {
  u32 r, i, h = HASH0;
  for (i = 0; i < 512; i++)
    blk_a[i] = i * 0x01010101u;
  for (r = 0; r < n; r++) {
    memcpy(blk_b, blk_a, sizeof blk_a);
    memset(blk_a + (r & 63), (int)r, 64);
    for (i = 0; i < 512; i++)
      blk_a[i] = blk_b[511 - i] + r;
    memcpy((u8 *)blk_b + 1, (u8 *)blk_a + 3, 1000);
    h = mix(h, blk_b[r & 511]);
  }
  return h;
}

/*---------------------------------------------------------------------------
 * Fixed point: a FIR filter in 16.16.
 *-------------------------------------------------------------------------*/

#define TAPS 16
#define SAMPLES 256
static s32 fir_in[SAMPLES + TAPS], fir_out[SAMPLES];
static const s32 fir_coef[TAPS] = {
    -393, -1048, -1179, 524,  4325, 9437, 13631, 15335,
    13631, 9437, 4325,  524, -1179, -1048, -393,  0};

BENCH(b_fir) {
  u32 r, h = HASH0;
  int i, k;
  for (i = 0; i < SAMPLES + TAPS; i++)
    fir_in[i] = ((i * 7919) % 2001 - 1000) << 6;
  for (r = 0; r < n; r++) {
    for (i = 0; i < SAMPLES; i++) {
      s32 acc = 0;
      for (k = 0; k < TAPS; k++)
        acc += (fir_in[i + k] * fir_coef[k]) >> 16;
      fir_out[i] = acc;
    }
    fir_in[r % SAMPLES] = fir_out[(r * 3) % SAMPLES];
    h = mix(h, (u32)fir_out[r % SAMPLES]);
  }
  return h;
}

/*---------------------------------------------------------------------------
 * Single precision: transforming vertices.
 *-------------------------------------------------------------------------*/

struct vec {
  float x, y, z, w;
};

static struct vec verts[64];

static void transform(const float m[16], struct vec *v) {
  float x = v->x, y = v->y, z = v->z, w = v->w;
  v->x = m[0] * x + m[1] * y + m[2] * z + m[3] * w;
  v->y = m[4] * x + m[5] * y + m[6] * z + m[7] * w;
  v->z = m[8] * x + m[9] * y + m[10] * z + m[11] * w;
  v->w = m[12] * x + m[13] * y + m[14] * z + m[15] * w;
}

BENCH(b_float) {
  static const float rot[16] = {0.9950042f, -0.0998334f, 0.0f, 0.5f,
                                0.0998334f, 0.9950042f,  0.0f, -0.25f,
                                0.0f,       0.0f,        1.0f, 0.125f,
                                0.0f,       0.0f,        0.0f, 1.0f};
  u32 r, h = HASH0;
  int i;
  for (i = 0; i < 64; i++) {
    verts[i].x = (float)(i % 8) - 3.5f;
    verts[i].y = (float)(i / 8) - 3.5f;
    verts[i].z = (float)i * 0.0625f;
    verts[i].w = 1.0f;
  }
  for (r = 0; r < n; r++) {
    for (i = 0; i < 64; i++)
      transform(rot, &verts[i]);
    h = mixf(h, verts[r & 63].x + verts[(r * 5) & 63].y);
  }
  return h;
}

/*---------------------------------------------------------------------------
 * Double precision: a few bodies orbiting.
 *-------------------------------------------------------------------------*/

struct body {
  double x, y, vx, vy, m;
};

BENCH(b_double) {
  struct body b[5];
  u32 r, h = HASH0;
  int i, j;
  for (i = 0; i < 5; i++) {
    b[i].x = i * 1.5 - 3.0;
    b[i].y = (i % 2) * 2.0 - 1.0;
    b[i].vx = 0.01 * i;
    b[i].vy = -0.02 * i;
    b[i].m = 1.0 + i * 0.25;
  }
  for (r = 0; r < n * 8; r++) {
    for (i = 0; i < 5; i++)
      for (j = i + 1; j < 5; j++) {
        double dx = b[j].x - b[i].x, dy = b[j].y - b[i].y;
        double d2 = dx * dx + dy * dy + 0.01;
        double f = 0.001 / d2;
        b[i].vx += dx * f * b[j].m;
        b[i].vy += dy * f * b[j].m;
        b[j].vx -= dx * f * b[i].m;
        b[j].vy -= dy * f * b[i].m;
      }
    for (i = 0; i < 5; i++) {
      b[i].x += b[i].vx;
      b[i].y += b[i].vy;
    }
  }
  for (i = 0; i < 5; i++)
    h = mixd(mixd(h, b[i].x), b[i].vy);
  return h;
}

/*---------------------------------------------------------------------------
 * 64-bit integers: a multiply-accumulate and a pseudo-random generator.
 *-------------------------------------------------------------------------*/

BENCH(b_int64) {
  static u64 state = 0x0123456789abcdefULL;
  u64 acc = 0;
  u32 r, i;
  for (r = 0; r < n; r++)
    for (i = 0; i < 64; i++) {
      state ^= state << 13;
      state ^= state >> 7;
      state ^= state << 17;
      acc += (state >> 32) * (state & 0xffffffffu) + (acc >> 3);
    }
  return mix64(mix64(HASH0, acc), state);
}

/*---------------------------------------------------------------------------
 * Division: the MPE has no divide instruction.
 *-------------------------------------------------------------------------*/

BENCH(b_divide) {
  u32 r, i, h = HASH0, x = 0x9e3779b9u, s = 0;
  for (r = 0; r < n; r++)
    for (i = 1; i < 64; i++) {
      x = x * 1103515245u + 12345u;
      s += (u32)((s32)(x >> 1) / -(s32)(i * 17 + (x & 255))) -
           (x % (i * 1000 + 1)) / 7;
      h ^= x / (i + (r & 15)) + x % 10;
    }
  return mix(h, s);
}

/*---------------------------------------------------------------------------
 * A bytecode interpreter: a dense switch in a loop.
 *-------------------------------------------------------------------------*/

enum op { PUSH, ADD, SUB, MUL, DUP, SWAP, JNZ, DEC, POP, HALT, XOR, SHL };

static const u8 program[] = {
    PUSH, 7, PUSH, 200, /* acc, counter */
    SWAP, PUSH, 3, MUL, PUSH, 5, ADD, PUSH, 0xff, XOR, SWAP, /* loop: 4 */
    DEC, DUP, JNZ, 4, POP, HALT};

static u32 run_program(void) {
  u32 stack[16];
  int sp = 0, pc = 0;
  for (;;) {
    switch (program[pc++]) {
    case PUSH: stack[sp++] = program[pc++]; break;
    case ADD: sp--; stack[sp - 1] += stack[sp]; break;
    case SUB: sp--; stack[sp - 1] -= stack[sp]; break;
    case MUL: sp--; stack[sp - 1] *= stack[sp]; break;
    case XOR: sp--; stack[sp - 1] ^= stack[sp]; break;
    case SHL: sp--; stack[sp - 1] <<= stack[sp] & 31; break;
    case DUP: stack[sp] = stack[sp - 1]; sp++; break;
    case SWAP: {
      u32 t = stack[sp - 1];
      stack[sp - 1] = stack[sp - 2];
      stack[sp - 2] = t;
      break;
    }
    case JNZ: {
      int target = program[pc++];
      if (stack[--sp])
        pc = target;
      break;
    }
    case DEC: stack[sp - 1]--; break;
    case POP: sp--; break;
    case HALT: return stack[sp - 1];
    }
  }
}

BENCH(b_interp) {
  u32 r, h = HASH0;
  for (r = 0; r < n; r++)
    h = mix(h, run_program());
  return h;
}

/*---------------------------------------------------------------------------
 * A hash table with open addressing.
 *-------------------------------------------------------------------------*/

#define HSIZE 512
static u32 hkeys[HSIZE];
static s32 hvals[HSIZE];

static u32 hash_key(u32 k) {
  k ^= k >> 16;
  k *= 0x45d9f3bu;
  k ^= k >> 16;
  return k;
}

static s32 *slot(u32 k) {
  u32 i = hash_key(k) & (HSIZE - 1);
  while (hkeys[i] && hkeys[i] != k)
    i = (i + 1) & (HSIZE - 1);
  hkeys[i] = k;
  return &hvals[i];
}

BENCH(b_hash) {
  u32 r, i, h = HASH0, state = 3;
  memset(hkeys, 0, sizeof hkeys);
  memset(hvals, 0, sizeof hvals);
  for (r = 0; r < n; r++)
    for (i = 0; i < 200; i++) {
      u32 k = rnd(&state) % 300 + 1;
      *slot(k) += (s32)i;
      h = mix(h, (u32)*slot(k ^ 1));
    }
  return h;
}

/*---------------------------------------------------------------------------
 * Bit twiddling.
 *-------------------------------------------------------------------------*/

BENCH(b_bits) {
  u32 r, i, h = HASH0, x = 0x12345678u;
  for (r = 0; r < n; r++)
    for (i = 0; i < 64; i++) {
      u32 c = x - ((x >> 1) & 0x55555555u);
      c = (c & 0x33333333u) + ((c >> 2) & 0x33333333u);
      c = (((c + (c >> 4)) & 0x0f0f0f0fu) * 0x01010101u) >> 24;
      x = (x << 5 | x >> 27) ^ (c * 0x9e3779b9u) ^ i;
      h += c ^ (x & 0xff);
    }
  return mix(h, x);
}

/*---------------------------------------------------------------------------
 * Structures copied and passed by value.
 *-------------------------------------------------------------------------*/

struct particle {
  s32 x, y, vx, vy;
  u16 life;
  u8 colour, flags;
};

static struct particle step_particle(struct particle p) {
  p.x += p.vx;
  p.y += p.vy;
  p.vy += 3;
  if (p.y > 10000) {
    p.y = 10000;
    p.vy = -p.vy / 2;
    p.flags |= 1;
  }
  p.life--;
  p.colour = (u8)(p.life >> 2);
  return p;
}

BENCH(b_struct) {
  static struct particle ps[32];
  u32 r, h = HASH0;
  int i;
  for (i = 0; i < 32; i++) {
    ps[i].x = i * 100;
    ps[i].y = i * 50;
    ps[i].vx = i - 16;
    ps[i].vy = -i;
    ps[i].life = 1000;
    ps[i].colour = 0;
    ps[i].flags = 0;
  }
  for (r = 0; r < n * 2; r++)
    for (i = 0; i < 32; i++)
      ps[i] = step_particle(ps[i]);
  for (i = 0; i < 32; i++)
    h = mix(mix(h, (u32)ps[i].y), ps[i].colour | (u32)ps[i].flags << 8);
  return h;
}

/*---------------------------------------------------------------------------
 * Calls: small functions with several arguments, through pointers too.
 *-------------------------------------------------------------------------*/

static s32 f3(s32 a, s32 b, s32 c) { return a * b - c; }
static s32 f5(s32 a, s32 b, s32 c, s32 d, s32 e) {
  return f3(a, b, c) + f3(c, d, e);
}
static s32 (*volatile fp5)(s32, s32, s32, s32, s32) = f5;

BENCH(b_calls) {
  u32 r, i;
  s32 s = 1;
  for (r = 0; r < n; r++)
    for (i = 0; i < 64; i++) {
      s = f5(s & 0xff, (s32)i, 3, (s32)r, s >> 4);
      s += fp5((s32)i, s & 7, 1, 2, 3);
    }
  return (u32)s;
}
