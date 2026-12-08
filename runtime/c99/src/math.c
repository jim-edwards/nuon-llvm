/*===-- math.c - C99 math functions the NUON SDK lacks --------------------===*
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 *===----------------------------------------------------------------------===*
 *
 * Built on the SDK's math library. fma rounds twice: there is no fused
 * multiply-add.
 *
 *===----------------------------------------------------------------------===*/

#include <math.h>

#define LN2 0.69314718055994530942

/* lgamma sets signgam, which the SDK's library uses but never defines. */
int signgam;

double trunc(double x) { return x < 0 ? ceil(x) : floor(x); }

double round(double x) {
  double t = trunc(x);
  if (fabs(x - t) >= 0.5)
    t += copysign(1.0, x);
  return t;
}

long lround(double x) { return (long)round(x); }
long long llround(double x) { return (long long)round(x); }

/* The SDK has no floating-point exceptions to leave unraised. */
double nearbyint(double x) { return rint(x); }
long lrint(double x) { return (long)rint(x); }
long long llrint(double x) { return (long long)rint(x); }

double fdim(double x, double y) {
  if (isnan(x) || isnan(y))
    return x + y;
  return x > y ? x - y : 0.0;
}

double fmax(double x, double y) {
  if (isnan(x))
    return y;
  if (isnan(y))
    return x;
  return x > y ? x : y;
}

double fmin(double x, double y) {
  if (isnan(x))
    return y;
  if (isnan(y))
    return x;
  return x < y ? x : y;
}

double fma(double x, double y, double z) { return x * y + z; }

double exp2(double x) { return pow(2.0, x); }

/* Exact for powers of two. */
double log2(double x) {
  int e;
  double m = frexp(x, &e);
  if (x <= 0 || isnan(x) || isinf(x))
    return log(x) / LN2;
  if (m == 0.5)
    return e - 1;
  return e + log(m) / LN2;
}

double scalbln(double x, long n) {
  if (n > 100000)
    n = 100000;
  else if (n < -100000)
    n = -100000;
  return scalbn(x, (int)n);
}

double nexttoward(double x, long double y) { return nextafter(x, y); }

double remquo(double x, double y, int *quo) {
  double r = remainder(x, y);
  double q = (x - r) / y;
  *quo = (int)fmod(fabs(q), 128.0) * (q < 0 ? -1 : 1);
  return r;
}

/* The Lanczos approximation (g = 7, n = 9), with the reflection formula
   below 1/2. */
double tgamma(double x) {
  static const double c[9] = {
      0.99999999999980993,  676.5203681218851,     -1259.1392167224028,
      771.32342877765313,   -176.61502916214059,   12.507343278686905,
      -0.13857109526572012, 9.9843695780195716e-6, 1.5056327351493116e-7};
  const double pi = 3.14159265358979323846;
  double a, t;
  int i;
  if (isnan(x))
    return x;
  if (x == floor(x) && x <= 0)
    return (x - x) / (x - x);
  if (x < 0.5)
    return pi / (sin(pi * x) * tgamma(1 - x));
  if (x > 171.7)
    return HUGE_VAL;
  /* Exact for small integers. */
  if (x == floor(x) && x <= 23) {
    a = 1;
    for (i = 2; i < x; i++)
      a *= i;
    return a;
  }
  x -= 1;
  a = c[0];
  t = x + 7.5;
  for (i = 1; i < 9; i++)
    a += c[i] / (x + i);
  return sqrt(2 * pi) * pow(t, x + 0.5) * exp(-t) * a;
}
