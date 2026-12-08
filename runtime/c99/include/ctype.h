/*===-- ctype.h - C99 additions to the NUON SDK's ctype.h -----------------===*
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 *===----------------------------------------------------------------------===*/

#include_next <ctype.h>

#ifndef NUON_C99_CTYPE_H
#define NUON_C99_CTYPE_H

#ifdef __cplusplus
extern "C" {
#endif

int isblank(int);

#ifdef __cplusplus
}

/* C++ has these as functions, which the SDK's library has too. The SDK's
   class bits have names C++ library code uses for its own. */
#undef isalnum
#undef isalpha
#undef iscntrl
#undef isdigit
#undef isgraph
#undef islower
#undef isprint
#undef ispunct
#undef isspace
#undef isupper
#undef isxdigit
#undef tolower
#undef toupper
#undef _U
#undef _L
#undef _N
#undef _S
#undef _P
#undef _C
#undef _X
#undef _B
#endif

#endif
