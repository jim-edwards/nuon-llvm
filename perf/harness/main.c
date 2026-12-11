/*
 * The harness of the performance tests: times a test's perf_run, cold and
 * then warm, between calls of perf_mark, which the runner watches for.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * nuance-cli --perf-mark notes the cycle counts each time MPE 3 reaches
 * perf_mark, and --break stops the run at perf_done. The first two marks,
 * back to back, measure the cost of a mark itself, which nuon-perf.py
 * takes off the timed runs. On the host (PERF_HOST) the program just
 * prints the checksum.
 */
#include "perf.h"

volatile int perf_opaque_zero;

#ifdef PERF_HOST
#include <stdio.h>
int main(void)
{
  u32 r;
  perf_setup();
  r = perf_run();
  printf("%08x\n", r);
  return 0;
}
#else
extern void kprintf(const char *fmt, ...);

/* In marks.c, where no compiler can inline them: the runner needs one
   address that every mark passes. */
void perf_mark(int n);
void perf_done(void);

int main(void)
{
  u32 cold, warm;
  perf_setup();
  perf_mark(0);
  perf_mark(1);
  cold = perf_run();
  perf_mark(2);
  perf_setup();
  perf_mark(3);
  warm = perf_run();
  perf_mark(4);
  kprintf("PERF %08x %08x\n", cold, warm);
  perf_done();
  for (;;)
    ;
}
#endif
