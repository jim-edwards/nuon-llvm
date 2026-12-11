/*
 * The interface between a performance test and its harness.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * A test is one C file defining perf_setup, which prepares its input, and
 * perf_run, the code that is timed, which returns a checksum of everything
 * it computed. The harness (main.c) runs it twice, with the caches cold and
 * then warm; both runs must return the same checksum, and that checksum
 * must be the one the test's file gives in a PERF_EXPECT line (computed on
 * the host, see nuon-perf.py).
 *
 * The tests are written in the C that both compilers take: C89 with GNU
 * extensions, as GCC 2.95 accepts it. They use the fixed-size types below
 * (long is 32 bits on NUON but not on the host), do not hash addresses, and
 * keep unsigned arithmetic where it may wrap.
 */
#ifndef PERF_H
#define PERF_H

typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;
typedef unsigned char u8;
typedef signed char s8;
typedef unsigned long long u64;
typedef long long s64;

void perf_setup(void);
u32 perf_run(void);

/* FNV-1a, a step at a time: a checksum that every value changes. */
#define HASH0 2166136261u
#define MIX(h, v) ((h) = ((h) ^ (u32)(v)) * 16777619u)

/* Keeps the compiler from computing a value at compile time or dropping
   a computation whose result is not otherwise used. */
#define OPAQUE(x) (perf_opaque_zero + (x))
extern volatile int perf_opaque_zero;

#endif
