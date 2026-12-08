/*===-- wchar.h - Wide character types for the NUON SDK -------------------===*
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 *===----------------------------------------------------------------------===*
 *
 * The SDK's C library has no wide character support. This header gives the
 * types that C++ library headers name; there are no wide character
 * functions.
 *
 *===----------------------------------------------------------------------===*/

#ifndef NUON_C99_WCHAR_H
#define NUON_C99_WCHAR_H

#define __need_size_t
#define __need_wchar_t
#define __need_wint_t
#define __need_NULL
#include <stddef.h>

typedef struct {
  int __count;
  unsigned __value;
} mbstate_t;

#define WCHAR_MIN __WCHAR_MIN__
#define WCHAR_MAX __WCHAR_MAX__
#define WEOF ((wint_t)-1)

#endif
