/*===-- math_forms.c - float and long double forms of math functions ------===*
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 *===----------------------------------------------------------------------===*
 *
 * The forms the SDK lacks call the double function.
 *
 *===----------------------------------------------------------------------===*/

#include <math.h>

float exp2f(float a0) { return exp2(a0); }

float fdimf(float a0, float a1) { return fdim(a0, a1); }

float fmaf(float a0, float a1, float a2) { return fma(a0, a1, a2); }

float fmaxf(float a0, float a1) { return fmax(a0, a1); }

float fminf(float a0, float a1) { return fmin(a0, a1); }

long long llrintf(float a0) { return llrint(a0); }

long long llroundf(float a0) { return llround(a0); }

float log2f(float a0) { return log2(a0); }

long lrintf(float a0) { return lrint(a0); }

long lroundf(float a0) { return lround(a0); }

float nearbyintf(float a0) { return nearbyint(a0); }

float nexttowardf(float a0, long double a1) { return nexttoward(a0, a1); }

float remquof(float a0, float a1, int *a2) { return remquo(a0, a1, a2); }

float roundf(float a0) { return round(a0); }

float scalblnf(float a0, long a1) { return scalbln(a0, a1); }

float tgammaf(float a0) { return tgamma(a0); }

float truncf(float a0) { return trunc(a0); }

long double acosl(long double a0) { return acos(a0); }

long double acoshl(long double a0) { return acosh(a0); }

long double asinl(long double a0) { return asin(a0); }

long double asinhl(long double a0) { return asinh(a0); }

long double atanl(long double a0) { return atan(a0); }

long double atan2l(long double a0, long double a1) { return atan2(a0, a1); }

long double atanhl(long double a0) { return atanh(a0); }

long double cbrtl(long double a0) { return cbrt(a0); }

long double ceill(long double a0) { return ceil(a0); }

long double copysignl(long double a0, long double a1) { return copysign(a0, a1); }

long double cosl(long double a0) { return cos(a0); }

long double coshl(long double a0) { return cosh(a0); }

long double erfl(long double a0) { return erf(a0); }

long double erfcl(long double a0) { return erfc(a0); }

long double expl(long double a0) { return exp(a0); }

long double exp2l(long double a0) { return exp2(a0); }

long double expm1l(long double a0) { return expm1(a0); }

long double fabsl(long double a0) { return fabs(a0); }

long double fdiml(long double a0, long double a1) { return fdim(a0, a1); }

long double floorl(long double a0) { return floor(a0); }

long double fmal(long double a0, long double a1, long double a2) { return fma(a0, a1, a2); }

long double fmaxl(long double a0, long double a1) { return fmax(a0, a1); }

long double fminl(long double a0, long double a1) { return fmin(a0, a1); }

long double fmodl(long double a0, long double a1) { return fmod(a0, a1); }

long double frexpl(long double a0, int *a1) { return frexp(a0, a1); }

long double hypotl(long double a0, long double a1) { return hypot(a0, a1); }

int ilogbl(long double a0) { return ilogb(a0); }

long double ldexpl(long double a0, int a1) { return ldexp(a0, a1); }

long double lgammal(long double a0) { return lgamma(a0); }

long long llrintl(long double a0) { return llrint(a0); }

long long llroundl(long double a0) { return llround(a0); }

long double logl(long double a0) { return log(a0); }

long double log10l(long double a0) { return log10(a0); }

long double log1pl(long double a0) { return log1p(a0); }

long double log2l(long double a0) { return log2(a0); }

long double logbl(long double a0) { return logb(a0); }

long lrintl(long double a0) { return lrint(a0); }

long lroundl(long double a0) { return lround(a0); }

long double modfl(long double a0, long double *a1) { return modf(a0, (double *)a1); }

long double nearbyintl(long double a0) { return nearbyint(a0); }

long double nextafterl(long double a0, long double a1) { return nextafter(a0, a1); }

long double nexttowardl(long double a0, long double a1) { return nexttoward(a0, a1); }

long double powl(long double a0, long double a1) { return pow(a0, a1); }

long double remainderl(long double a0, long double a1) { return remainder(a0, a1); }

long double remquol(long double a0, long double a1, int *a2) { return remquo(a0, a1, a2); }

long double rintl(long double a0) { return rint(a0); }

long double roundl(long double a0) { return round(a0); }

long double scalblnl(long double a0, long a1) { return scalbln(a0, a1); }

long double scalbnl(long double a0, int a1) { return scalbn(a0, a1); }

long double sinl(long double a0) { return sin(a0); }

long double sinhl(long double a0) { return sinh(a0); }

long double sqrtl(long double a0) { return sqrt(a0); }

long double tanl(long double a0) { return tan(a0); }

long double tanhl(long double a0) { return tanh(a0); }

long double tgammal(long double a0) { return tgamma(a0); }

long double truncl(long double a0) { return trunc(a0); }
