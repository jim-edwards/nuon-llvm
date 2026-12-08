/*===-- stdio.c - C99 stdio functions the NUON SDK lacks ------------------===*
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 *===----------------------------------------------------------------------===*/

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

struct sink {
  char *p;
  size_t left;
};

/* Keeps what fits and takes the rest as written. */
static int sink_write(void *cookie, const char *buf, int n) {
  struct sink *s = cookie;
  size_t k = (size_t)n < s->left ? (size_t)n : s->left;
  memcpy(s->p, buf, k);
  s->p += k;
  s->left -= k;
  return n;
}

/* vfprintf writes to an unbuffered FILE through its write function. The
   SDK's string FILEs, as sprintf uses, do not stop at their size. */
int vsnprintf(char *buf, size_t size, const char *fmt, va_list ap) {
  struct sink s = {buf, size ? size - 1 : 0};
  FILE f;
  int n;
  memset(&f, 0, sizeof f);
  f._flags = __SWR | __SNBF;
  f._file = -1;
  f._cookie = &s;
  f._write = sink_write;
  f._data = _REENT;
  n = vfprintf(&f, fmt, ap);
  if (size)
    *s.p = 0;
  return n;
}

int snprintf(char *buf, size_t size, const char *fmt, ...) {
  va_list ap;
  int n;
  va_start(ap, fmt);
  n = vsnprintf(buf, size, fmt, ap);
  va_end(ap);
  return n;
}
