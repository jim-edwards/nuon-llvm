/*===-- mulsf3.c - The SDK's float multiplication, cache safe -------------===*
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 *===----------------------------------------------------------------------===*
 *
 * The SDK's libgcc multiplies floats with a hand-written __mulsf3 whose
 * rounding was fixed in 2024 (src/float-mul-fix). That fixed copy was
 * assembled without cache padding: linked, its packets cross 32-byte cache
 * lines, and on a real NUON every multiplication faults or returns garbage.
 *
 * This one gives the same results bit for bit, so programs built with clang
 * and with mgcc still compute the same: no infinities, NaNs or subnormals
 * (exponent field 0 is taken as normal), the exponent wraps on overflow,
 * +0 for any operand that is +0 and rounding half up. -lieeefp, which comes
 * first on the command line, replaces it with compiler-rt's IEEE 754 one.
 *
 *===----------------------------------------------------------------------===*/

typedef unsigned int u32;

static u32 bits(float f) {
  u32 u;
  __builtin_memcpy(&u, &f, sizeof u);
  return u;
}

static float from_bits(u32 u) {
  float f;
  __builtin_memcpy(&f, &u, sizeof f);
  return f;
}

float __mulsf3(float fa, float fb) {
  u32 a = bits(fa), b = bits(fb);
  if (a == 0 || b == 0)
    return from_bits(0);
  u32 sign = (a ^ b) & 0x80000000u;
  u32 exp = ((a >> 23) & 0xff) - 127 + ((b >> 23) & 0xff);
  /* 24-bit mantissas with their leading ones: as ints, the product is one
     multiply instruction. */
  int ma = (int)((a & 0x7fffff) | 0x800000);
  int mb = (int)((b & 0x7fffff) | 0x800000);
  u32 prod = (u32)(((long long)ma * mb) >> 16);
  /* The product is in [2^30, 2^32). Rounded at bit 7, it is normalized by
     a shift of 7; when that rounding carries it to 2^31 or more, it is
     rounded at bit 8 instead and shifted by 8, and the exponent is one
     higher. */
  u32 hi = (prod + 0x40) >> 31;
  u32 m = (prod + 0x40 + (hi << 6)) >> (7 + hi);
  exp += hi;
  return from_bits(sign | (exp << 23) | (m & ~0x800000u));
}
