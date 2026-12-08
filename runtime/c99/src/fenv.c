/*===-- fenv.c - Floating-point environment for the NUON SDK --------------===*
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 *===----------------------------------------------------------------------===*/

#include <fenv.h>

int feclearexcept(int e) { return e != 0; }

int fegetexceptflag(fexcept_t *f, int e) {
  (void)e;
  *f = 0;
  return 0;
}

int feraiseexcept(int e) { return e != 0; }

int fesetexceptflag(const fexcept_t *f, int e) {
  (void)f;
  return e != 0;
}

int fetestexcept(int e) {
  (void)e;
  return 0;
}

int fegetround(void) { return FE_TONEAREST; }
int fesetround(int r) { return r != FE_TONEAREST; }

int fegetenv(fenv_t *env) {
  *env = 0;
  return 0;
}

int feholdexcept(fenv_t *env) {
  *env = 0;
  return 0;
}

int fesetenv(const fenv_t *env) {
  (void)env;
  return 0;
}

int feupdateenv(const fenv_t *env) {
  (void)env;
  return 0;
}
