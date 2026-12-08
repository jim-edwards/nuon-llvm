/*===-- sys/time.h - Additions to the NUON SDK's sys/time.h ---------------===*
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 *===----------------------------------------------------------------------===*/

#include_next <sys/time.h>

#ifndef NUON_C99_SYS_TIME_H
#define NUON_C99_SYS_TIME_H

#ifdef __cplusplus
extern "C" {
#endif

/* In the SDK's library but not declared by its header. */
int gettimeofday(struct timeval *, void *);

#ifdef __cplusplus
}
#endif

#endif
