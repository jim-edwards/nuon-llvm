/*
 * The addresses the runner watches, apart from main.c so that they are
 * never inlined.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
volatile int perf_marks;

void perf_mark(int n) { perf_marks = n; }
void perf_done(void) { perf_marks = -1; }
