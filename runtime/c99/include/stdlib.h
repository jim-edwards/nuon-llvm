/*===-- stdlib.h - C99 additions to the NUON SDK's stdlib.h ---------------===*
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 *===----------------------------------------------------------------------===*/

#include_next <stdlib.h>

#ifndef NUON_C99_STDLIB_H
#define NUON_C99_STDLIB_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  long long quot;
  long long rem;
} lldiv_t;

long long llabs(long long);
lldiv_t lldiv(long long, long long);
long long atoll(const char *);
long long strtoll(const char *, char **, int);
unsigned long long strtoull(const char *, char **, int);
float strtof(const char *, char **);
long double strtold(const char *, char **);
void *aligned_alloc(size_t, size_t);
int posix_memalign(void **, size_t, size_t);
void _Exit(int) __attribute__((__noreturn__));

#ifdef __cplusplus
}
#endif

#endif
