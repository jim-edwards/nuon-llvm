/*
 * cctest: floating point (soft float on the MPE), conversions and libm.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * Results are checked bit for bit, so the two compilers' floating-point
 * helpers (libgcc's for mgcc, compiler-rt's for clang) must round alike.
 */
#include <math.h>
#include "cctest.h"

static volatile float fv[] = {0.0f,    1.0f,     -1.0f,   0.5f,     3.14159265f,
                              -2.75f,  1e10f,    -1e-10f, 123456.789f,
                              0.1f,    65536.0f, 1.0f / 3.0f, -7.25e-3f};
static volatile double dv[] = {0.0,     1.0,      -1.0,    0.5,
                               3.141592653589793,  -2.75,  1e100,
                               -1e-100, 123456.789, 0.1,   4294967296.0,
                               1.0 / 3.0, -7.25e-3};
#define NF (sizeof(fv) / sizeof(fv[0]))
#define ND (sizeof(dv) / sizeof(dv[0]))

TEST(t_float) {
  u32 h = HASH0;
  unsigned i, j;
  for (i = 0; i < NF; i++)
    for (j = 0; j < NF; j++) {
      float a = fv[i], b = fv[j];
      h = mixf(h, a + b);
      h = mixf(h, a - b);
      h = mixf(h, a * b);
      if (b != 0.0f)
        h = mixf(h, a / b);
      h = mix(h, (u32)(a < b) | (u32)(a <= b) << 1 | (u32)(a == b) << 2 |
                     (u32)(a != b) << 3 | (u32)(a > b) << 4 |
                     (u32)(a >= b) << 5);
      h = mixf(h, -a * 2.5f + b * 0.125f);
      h = mixf(h, a > b ? a : b);
    }
  return h;
}

TEST(t_double) {
  u32 h = HASH0;
  unsigned i, j;
  for (i = 0; i < ND; i++)
    for (j = 0; j < ND; j++) {
      double a = dv[i], b = dv[j];
      h = mixd(h, a + b);
      h = mixd(h, a - b);
      h = mixd(h, a * b);
      if (b != 0.0)
        h = mixd(h, a / b);
      h = mix(h, (u32)(a < b) | (u32)(a <= b) << 1 | (u32)(a == b) << 2 |
                     (u32)(a != b) << 3 | (u32)(a > b) << 4 |
                     (u32)(a >= b) << 5);
      h = mixd(h, (a + 1.0) * (b - 1.0) / 3.0);
    }
  return h;
}

TEST(t_fconv) {
  u32 h = HASH0;
  unsigned i;
  static const s32 ints[] = {0, 1, -1, 7, -100, 16777217, -16777217,
                             0x7fffffff, -0x7fffffff - 1, 123456789};
  /* Unsigned values a float holds exactly: the SDK's conversion of others
     is wrong (it gives 0xffffffff as 2^33 and truncates where it should
     round), clang's is right. */
  static const u32 exact[] = {0, 1, 7, 0xffffff, 0x1000000, 0x7fffff80,
                              0x80000000u, 0xffffff00u};
  for (i = 0; i < sizeof ints / sizeof ints[0]; i++) {
    s32 n = opaques(ints[i]);
    u32 u = (u32)n;
    s64 l = (s64)n * 1000003;
    h = mixf(h, (float)n);
    h = mixd(h, (double)n);
    h = mixd(h, (double)u);
    h = mixd(h, (double)l);
    h = mixf(h, (float)l);
  }
  for (i = 0; i < sizeof exact / sizeof exact[0]; i++)
    h = mixf(h, (float)opaque(exact[i]));
  for (i = 0; i < NF; i++) {
    float f = fv[i];
    double d = f;
    h = mixd(h, d);
    if (f > -2e9f && f < 2e9f) {
      h = mix(h, (u32)(s32)f);
      h = mix(h, (u32)(s16)(s32)f);
    }
    if (f >= 0.0f && f < 4e9f)
      h = mix(h, (u32)f);
  }
  for (i = 0; i < ND; i++) {
    double d = dv[i];
    h = mixf(h, (float)d);
    if (d > -9e18 && d < 9e18)
      h = mix64(h, (u64)(s64)d);
    if (d > -2e9 && d < 2e9)
      h = mix(h, (u32)(s32)(d * 1000.0));
  }
  return h;
}

TEST(t_math) {
  u32 h = HASH0;
  int i;
  for (i = -8; i <= 8; i++) {
    double x = i * 0.375;
    float y = (float)x;
    /* libm results, truncated a little: the library is the same in both
       builds, so this checks how the compiler calls it. */
    h = mix(h, (u32)(s32)(sin(x) * 1e6));
    h = mix(h, (u32)(s32)(cos(x) * 1e6));
    h = mix(h, (u32)(s32)(exp(x) * 1e4));
    h = mix(h, (u32)(s32)(atan2(x, 1.5) * 1e6));
    h = mix(h, (u32)(s32)(fabs(x) * 1e6));
    h = mix(h, (u32)(s32)(floor(x * 3.0)));
    h = mix(h, (u32)(s32)(ceil(x * 3.0)));
    h = mix(h, (u32)(s32)(fmod(x * 7.0, 2.5) * 1e6));
    if (x > 0) {
      h = mix(h, (u32)(s32)(sqrt(x) * 1e6));
      h = mix(h, (u32)(s32)(log(x) * 1e6));
      h = mix(h, (u32)(s32)(pow(x, 1.5) * 1e6));
    }
    h = mix(h, (u32)(s32)(y * y * 1000.0f));
  }
  return h;
}
