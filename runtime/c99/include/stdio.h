/*===-- stdio.h - C99 additions to the NUON SDK's stdio.h -----------------===*
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 *===----------------------------------------------------------------------===*/

#include_next <stdio.h>

#ifndef NUON_C99_STDIO_H
#define NUON_C99_STDIO_H

#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

int snprintf(char *, size_t, const char *, ...)
    __attribute__((__format__(__printf__, 3, 4)));
int vsnprintf(char *, size_t, const char *, va_list)
    __attribute__((__format__(__printf__, 3, 0)));

#ifdef __cplusplus
}

/* C++ has these as functions, which the SDK's library has too. */
#undef clearerr
#undef feof
#undef ferror
#undef fileno
#undef getc
#undef getchar
#undef putc
#undef putchar
#endif

#endif
