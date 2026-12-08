/*===-- unord.c - Unordered comparisons for soft float --------------------===*
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 *===----------------------------------------------------------------------===*
 *
 * The SDK's libgcc has the other comparisons. compiler-rt keeps these in the
 * same files as its own versions of those, so they are here on their own.
 *
 *===----------------------------------------------------------------------===*/

typedef unsigned int u32;
typedef unsigned long long u64;

int __unordsf2(float a, float b) {
  union {
    float f;
    u32 u;
  } x = {a}, y = {b};
  return (x.u & 0x7fffffffu) > 0x7f800000u || (y.u & 0x7fffffffu) > 0x7f800000u;
}

int __unorddf2(double a, double b) {
  union {
    double f;
    u64 u;
  } x = {a}, y = {b};
  const u64 Inf = 0x7ff0000000000000ull, Abs = 0x7fffffffffffffffull;
  return (x.u & Abs) > Inf || (y.u & Abs) > Inf;
}
