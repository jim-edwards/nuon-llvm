/*
 * cctest: a test and benchmark program for NUON C and C++ compilers.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * Each feature test exercises one area of the compiler and returns a
 * checksum of everything it computed. Each benchmark does n units of work
 * and returns a checksum too, so it is checked as well as timed. The
 * expected checksums are those of a build with the VM Labs compiler (mgcc);
 * see expected.h.
 *
 * The code must compile with mgcc (GCC 2.95, C89 with GNU extensions) and
 * with clang, and its results must not depend on the compiler: no undefined
 * or unspecified behaviour, no addresses in checksums.
 */
#ifndef CCTEST_H
#define CCTEST_H

typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;
typedef unsigned char u8;
typedef signed char s8;
typedef unsigned long long u64;
typedef long long s64;

#ifdef __cplusplus
extern "C" {
#endif

/* Mixes a 32-bit value into a checksum (FNV-1a over the four bytes). */
u32 mix(u32 h, u32 v);
u32 mix64(u32 h, u64 v);
u32 mixf(u32 h, float f);
u32 mixd(u32 h, double d);
u32 mixs(u32 h, const char *s);
u32 mixmem(u32 h, const void *p, unsigned n);
#define HASH0 2166136261u

/* Values the optimizer cannot see through. */
extern volatile s32 v_zero, v_one, v_two, v_minus1, v_big;
extern volatile u32 v_u7;
u32 opaque(u32 x);
s32 opaques(s32 x);

/* A small deterministic generator. */
u32 rnd(u32 *state);

/* Feature tests. */
#define TEST(name) u32 name(void)
TEST(t_int32); TEST(t_int_small); TEST(t_int64); TEST(t_divmod);
TEST(t_shift); TEST(t_compare); TEST(t_convert); TEST(t_bitops);
TEST(t_float); TEST(t_double); TEST(t_fconv); TEST(t_math);
TEST(t_struct); TEST(t_struct_pass); TEST(t_union); TEST(t_bitfield);
TEST(t_array); TEST(t_pointer); TEST(t_funcptr); TEST(t_string);
TEST(t_switch); TEST(t_loops); TEST(t_goto); TEST(t_recursion);
TEST(t_varargs); TEST(t_manyargs); TEST(t_setjmp); TEST(t_static);
TEST(t_volatile); TEST(t_alloca); TEST(t_gnu); TEST(t_libc);
TEST(t_sprintf); TEST(t_qsort); TEST(t_ctype); TEST(t_bigframe);
TEST(t_cxx_class); TEST(t_cxx_virtual); TEST(t_cxx_template);
TEST(t_cxx_except); TEST(t_cxx_rtti); TEST(t_cxx_ctor);

/* Benchmarks: n units of work. */
#define BENCH(name) u32 name(u32 n)
BENCH(b_dhry); BENCH(b_sieve); BENCH(b_fib); BENCH(b_matmul);
BENCH(b_crc32); BENCH(b_qsort); BENCH(b_sort); BENCH(b_list);
BENCH(b_strops); BENCH(b_memcpy); BENCH(b_fir); BENCH(b_float);
BENCH(b_double); BENCH(b_int64); BENCH(b_divide); BENCH(b_interp);
BENCH(b_hash); BENCH(b_bits); BENCH(b_struct); BENCH(b_calls);
BENCH(b_cxx_virtual); BENCH(b_cxx_template);

/* The other compiler's copies of the C benchmarks (bench.c built with
   CCTEST_ALT), when the build has them. */
#define ALT(name) u32 alt_##name(u32 n)
ALT(b_dhry); ALT(b_sieve); ALT(b_fib); ALT(b_matmul); ALT(b_crc32);
ALT(b_qsort); ALT(b_sort); ALT(b_list); ALT(b_strops); ALT(b_memcpy);
ALT(b_fir); ALT(b_float); ALT(b_double); ALT(b_int64); ALT(b_divide);
ALT(b_interp); ALT(b_hash); ALT(b_bits); ALT(b_struct); ALT(b_calls);

#ifdef __cplusplus
}
#endif

#endif
