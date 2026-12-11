// LLDB reads a NUON program: the architecture, disassembly and line tables.
// REQUIRES: lldb
// RUN: clang --target=nuon -g -O0 -c %s -o %t.o
// RUN: ld.lld -e _sum %t.o -o %t.elf
// RUN: lldb -b -o "target create %t.elf" -o "disassemble -n square -c 3" \
// RUN:   -o "breakpoint set -n square" -o "breakpoint set -f target.c -l 27" \
// RUN:   | FileCheck %s

// CHECK: Current executable set to '{{.*}}.elf' (nuon).
// CHECK: elf`square:
// CHECK-NEXT: <+0>: {{.*}}sub {{ *}}#16,r31
// CHECK-NEXT: <+4>: st_v {{ *}}v7,(r31)
// CHECK-NEXT: <+8>: {{.*}}mv_s {{ *}}r31,r30
// CHECK: Breakpoint 1: where = {{.*}}`square + {{[0-9]+}} at target.c:19:
// CHECK: Breakpoint 2: where = {{.*}}`sum + {{[0-9]+}} at target.c:27:

int square(int v)
{
  int r = v * v;
  return r;
}

int sum(int *p, int n)
{
  int total = 0;
  for (int i = 0; i < n; i++)
    total += square(p[i]);
  return total;
}
