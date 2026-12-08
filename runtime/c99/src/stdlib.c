/*===-- stdlib.c - C99 stdlib functions the NUON SDK lacks ----------------===*
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 *===----------------------------------------------------------------------===*/

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>

long long llabs(long long x) { return x < 0 ? -x : x; }

lldiv_t lldiv(long long n, long long d) {
  lldiv_t r = {n / d, n % d};
  return r;
}

intmax_t imaxabs(intmax_t x) { return x < 0 ? -x : x; }

imaxdiv_t imaxdiv(intmax_t n, intmax_t d) {
  imaxdiv_t r = {n / d, n % d};
  return r;
}

/* Converts the magnitude; *neg is set for a leading minus sign. */
static unsigned long long strtomag(const char *s, char **end, int base,
                                   int *neg, int *overflow) {
  const char *p = s;
  unsigned long long v = 0;
  int any = 0;
  *neg = 0;
  *overflow = 0;
  while (isspace((unsigned char)*p))
    p++;
  if (*p == '-' || *p == '+')
    *neg = *p++ == '-';
  if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X') &&
      isxdigit((unsigned char)p[2])) {
    p += 2;
    base = 16;
  } else if (base == 0) {
    base = *p == '0' ? 8 : 10;
  }
  for (;; p++) {
    int c = (unsigned char)*p, d;
    if (isdigit(c))
      d = c - '0';
    else if (isalpha(c))
      d = tolower(c) - 'a' + 10;
    else
      break;
    if (d >= base)
      break;
    any = 1;
    if (v > (ULLONG_MAX - d) / base)
      *overflow = 1;
    else
      v = v * base + d;
  }
  if (end)
    *end = (char *)(any ? p : s);
  return v;
}

long long strtoll(const char *s, char **end, int base) {
  int neg, overflow;
  unsigned long long v = strtomag(s, end, base, &neg, &overflow);
  if (overflow || v > (neg ? -(unsigned long long)LLONG_MIN : LLONG_MAX)) {
    errno = ERANGE;
    return neg ? LLONG_MIN : LLONG_MAX;
  }
  return neg ? -(long long)v : (long long)v;
}

unsigned long long strtoull(const char *s, char **end, int base) {
  int neg, overflow;
  unsigned long long v = strtomag(s, end, base, &neg, &overflow);
  if (overflow) {
    errno = ERANGE;
    return ULLONG_MAX;
  }
  return neg ? -v : v;
}

long long atoll(const char *s) { return strtoll(s, 0, 10); }

intmax_t strtoimax(const char *s, char **end, int base) {
  return strtoll(s, end, base);
}

uintmax_t strtoumax(const char *s, char **end, int base) {
  return strtoull(s, end, base);
}

float strtof(const char *s, char **end) { return (float)strtod(s, end); }
long double strtold(const char *s, char **end) { return strtod(s, end); }

/* The SDK's malloc returns 8-byte aligned blocks and has no way to align
   further that its free would accept, so larger alignments fail. */
void *aligned_alloc(size_t align, size_t size) {
  if (align > 8) {
    errno = EINVAL;
    return 0;
  }
  return malloc(size);
}

int posix_memalign(void **out, size_t align, size_t size) {
  void *p;
  if (align < sizeof(void *) || (align & (align - 1)))
    return EINVAL;
  p = aligned_alloc(align, size);
  if (!p)
    return ENOMEM;
  *out = p;
  return 0;
}

void _Exit(int status) { _exit(status); }
