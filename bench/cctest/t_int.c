/*
 * cctest: integer arithmetic, conversions and bit operations.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "cctest.h"

static const s32 vals[] = {0,          1,       -1,      2,       -2,
                           7,          -7,      100,     -100,    255,
                           256,        -129,    32767,   -32768,  65535,
                           65536,      1000000, -999999, 12345678,
                           0x7fffffff, -0x7fffffff - 1, 0x55aa55aa,
                           (s32)0xdeadbeef};
#define NV (sizeof(vals) / sizeof(vals[0]))

TEST(t_int32) {
  u32 h = HASH0;
  unsigned i, j;
  for (i = 0; i < NV; i++)
    for (j = 0; j < NV; j++) {
      s32 a = opaques(vals[i]), b = opaques(vals[j]);
      u32 ua = (u32)a, ub = (u32)b;
      h = mix(h, ua + ub);
      h = mix(h, ua - ub);
      h = mix(h, ua * ub);
      h = mix(h, (u32)(a & b));
      h = mix(h, (u32)(a | b));
      h = mix(h, (u32)(a ^ b));
      h = mix(h, (u32)~a);
      h = mix(h, (u32)-ua);
      h = mix(h, ua * 3 + ub * 5 - (ua ^ 0x1234));
    }
  return h;
}

TEST(t_int_small) {
  u32 h = HASH0;
  unsigned i, j;
  for (i = 0; i < NV; i++) {
    s8 c = (s8)opaques(vals[i]);
    u8 uc = (u8)opaques(vals[i]);
    s16 s = (s16)opaques(vals[i]);
    u16 us = (u16)opaques(vals[i]);
    h = mix(h, (u32)c);
    h = mix(h, uc);
    h = mix(h, (u32)s);
    h = mix(h, us);
    for (j = 0; j < NV; j++) {
      s8 d = (s8)opaques(vals[j]);
      s16 t = (s16)opaques(vals[j]);
      u8 ud = (u8)opaques(vals[j]);
      u16 ut = (u16)opaques(vals[j]);
      s8 cs = (s8)(c + d);
      u8 ucs = (u8)(uc * ud);
      s16 ss = (s16)(s - t);
      u16 uss = (u16)(us * ut);
      h = mix(h, (u32)cs);
      h = mix(h, ucs);
      h = mix(h, (u32)ss);
      h = mix(h, uss);
      h = mix(h, (u32)(c < d) | (u32)(uc < ud) << 1 | (u32)(s < t) << 2 |
                     (u32)(us < ut) << 3);
      if (d)
        h = mix(h, (u32)(c / d) ^ (u32)(c % d) << 8);
      if (t && !(s == -32768 && t == -1))
        h = mix(h, (u32)(s / t) ^ (u32)(s % t) << 16);
    }
  }
  return h;
}

TEST(t_int64) {
  static const s64 w[] = {0,
                          1,
                          -1,
                          0x7fffffffLL,
                          0x80000000LL,
                          0xffffffffLL,
                          0x100000000LL,
                          -0x100000000LL,
                          0x123456789abcdefLL,
                          -0x123456789abcdefLL,
                          0x7fffffffffffffffLL,
                          -0x7fffffffffffffffLL - 1,
                          1000000007LL,
                          -3};
  u32 h = HASH0;
  unsigned i, j, n = sizeof(w) / sizeof(w[0]);
  for (i = 0; i < n; i++)
    for (j = 0; j < n; j++) {
      s64 a = w[i] + v_zero, b = w[j] + v_zero;
      u64 ua = (u64)a, ub = (u64)b;
      h = mix64(h, ua + ub);
      h = mix64(h, ua - ub);
      h = mix64(h, ua * ub);
      h = mix64(h, ua & ~ub);
      h = mix64(h, ua | (ub >> 7));
      h = mix(h, (u32)(a < b) | (u32)(ua < ub) << 1 | (u32)(a == b) << 2 |
                     (u32)(a >= b) << 3);
      if (b != 0 && !(b == -1 && a == w[11]))
        h = mix64(h, (u64)(a / b));
      /* The SDK's __moddi3 is wrong for negative operands (and crashes on
         some), so signed remainders are taken of non-negative ones. */
      if (a >= 0 && b > 0)
        h = mix64(h, (u64)(a % b));
      if (ub != 0) {
        h = mix64(h, ua / ub);
        h = mix64(h, ua % ub);
      }
      h = mix64(h, ua << (j % 64));
      h = mix64(h, ua >> (i % 64));
      h = mix64(h, (u64)(a >> (j % 64)));
    }
  return h;
}

TEST(t_divmod) {
  u32 h = HASH0;
  unsigned i;
  u32 state = 1;
  for (i = 0; i < 400; i++) {
    u32 a = rnd(&state) ^ (rnd(&state) << 16);
    u32 b = (rnd(&state) >> (i % 24)) + 1;
    s32 sa = (s32)a, sb = (s32)b * ((i & 1) ? -1 : 1);
    h = mix(h, a / b);
    h = mix(h, a % b);
    if (!(sa == (s32)0x80000000 && sb == -1)) {
      h = mix(h, (u32)(sa / sb));
      h = mix(h, (u32)(sa % sb));
    }
    /* Division by constants the compiler may turn into multiplications. */
    h = mix(h, a / 3);
    h = mix(h, a / 7);
    h = mix(h, a / 10);
    h = mix(h, a % 10);
    h = mix(h, a / 1000);
    h = mix(h, (u32)(sa / 3));
    h = mix(h, (u32)(sa / -5));
    h = mix(h, (u32)(sa % 16));
    h = mix(h, (u32)(sa / 16));
    h = mix(h, (u32)(sa / 0x10000));
  }
  return h;
}

TEST(t_shift) {
  u32 h = HASH0;
  unsigned i, s;
  for (i = 0; i < NV; i++)
    for (s = 0; s < 32; s++) {
      s32 a = opaques(vals[i]);
      u32 ua = (u32)a, sh = opaque(s);
      h = mix(h, ua << sh);
      h = mix(h, ua >> sh);
      h = mix(h, (u32)(a >> sh));
      h = mix(h, (ua << sh) | (ua >> ((32 - sh) & 31)));
    }
  /* Constant shifts. */
  for (i = 0; i < NV; i++) {
    s32 a = opaques(vals[i]);
    u32 ua = (u32)a;
    h = mix(h, ua << 1 ^ ua << 7 ^ ua << 16 ^ ua << 31);
    h = mix(h, ua >> 1 ^ ua >> 8 ^ ua >> 17 ^ ua >> 31);
    h = mix(h, (u32)(a >> 1 ^ a >> 9 ^ a >> 24 ^ a >> 31));
  }
  return h;
}

TEST(t_compare) {
  u32 h = HASH0, bits;
  unsigned i, j;
  for (i = 0; i < NV; i++)
    for (j = 0; j < NV; j++) {
      s32 a = opaques(vals[i]), b = opaques(vals[j]);
      u32 ua = (u32)a, ub = (u32)b;
      bits = (u32)(a < b) | (u32)(a <= b) << 1 | (u32)(a > b) << 2 |
             (u32)(a >= b) << 3 | (u32)(a == b) << 4 | (u32)(a != b) << 5 |
             (u32)(ua < ub) << 6 | (u32)(ua <= ub) << 7 |
             (u32)(ua > ub) << 8 | (u32)(ua >= ub) << 9 |
             (u32)(a < 0) << 10 | (u32)(a > 100) << 11 |
             (u32)(ua > 100) << 12 | (u32)!a << 13 |
             (u32)(a && b) << 14 | (u32)(a || b) << 15;
      h = mix(h, bits);
      h = mix(h, (u32)(a < b ? a : b));
      h = mix(h, ua > ub ? ua : ub);
    }
  return h;
}

TEST(t_convert) {
  u32 h = HASH0;
  unsigned i;
  for (i = 0; i < NV; i++) {
    s32 a = opaques(vals[i]);
    u32 ua = (u32)a;
    s64 la = a;
    u64 lua = ua;
    h = mix64(h, (u64)la);
    h = mix64(h, lua);
    h = mix(h, (u32)(s8)a);
    h = mix(h, (u32)(u8)a);
    h = mix(h, (u32)(s16)a);
    h = mix(h, (u32)(u16)a);
    h = mix(h, (u32)(s32)(s8)(u8)ua);
    h = mix(h, (u32)(u16)(s16)(s8)a);
    h = mix(h, (u32)(s32)(la * 3 >> 1));
    h = mix(h, (u32)(lua * lua >> 32));
    h = mix(h, (u32)((s64)a * (s64)a >> 32));
    h = mix(h, (u32)!!a);
  }
  return h;
}

static unsigned popcount(u32 x) {
  unsigned n = 0;
  while (x) {
    x &= x - 1;
    n++;
  }
  return n;
}

static u32 reverse(u32 x) {
  x = (x & 0x55555555u) << 1 | (x >> 1 & 0x55555555u);
  x = (x & 0x33333333u) << 2 | (x >> 2 & 0x33333333u);
  x = (x & 0x0f0f0f0fu) << 4 | (x >> 4 & 0x0f0f0f0fu);
  x = (x & 0x00ff00ffu) << 8 | (x >> 8 & 0x00ff00ffu);
  return x << 16 | x >> 16;
}

static unsigned clz(u32 x) {
  unsigned n = 0;
  if (!x)
    return 32;
  while (!(x & 0x80000000u)) {
    x <<= 1;
    n++;
  }
  return n;
}

TEST(t_bitops) {
  u32 h = HASH0;
  unsigned i;
  u32 state = 99;
  for (i = 0; i < 300; i++) {
    u32 x = rnd(&state) ^ rnd(&state) << 13;
    h = mix(h, popcount(x));
    h = mix(h, reverse(x));
    h = mix(h, clz(x >> (i % 32)));
    h = mix(h, x & -x);
    h = mix(h, x & (x - 1));
    h = mix(h, x | (x + 1));
    h = mix(h, (x >> 16) | (x << 16));
    h = mix(h, (x & 0xff) << 24 | (x & 0xff00) << 8 | (x >> 8 & 0xff00) |
                   x >> 24);
    h = mix(h, (u32)(((s32)(x << 3)) >> 3));
  }
  return h;
}
