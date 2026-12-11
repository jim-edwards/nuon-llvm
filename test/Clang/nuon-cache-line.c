// -mcache-line=N: code for an instruction cache whose lines are N bytes or
// more (default 32, as llama -c); longer lines need less padding.
// RUN: clang --target=nuon -mcache-line=64 -### -c %s 2>&1 | FileCheck --check-prefix=C64 %s
// RUN: clang --target=nuon -mcache-line=64 -### -c -x assembler %s 2>&1 | FileCheck --check-prefix=C64 %s
// RUN: not clang --target=nuon -mcache-line=48 -c %s -o /dev/null 2>&1 | FileCheck --check-prefix=BAD %s
// RUN: clang --target=nuon -O2 -c %s -o %t32.o
// RUN: clang --target=nuon -O2 -mcache-line=64 -c %s -o %t64.o
// RUN: llvm-readobj -S %t32.o | FileCheck --check-prefix=ALIGN32 %s
// RUN: llvm-readobj -S %t64.o | FileCheck --check-prefix=ALIGN64 %s

// C64: "-nuon-cache=64"
// BAD: invalid value '48' in '-mcache-line=48'

// Code starts on a line, so that packets can be placed within lines.
// ALIGN32: Name: .text
// ALIGN32: AddressAlignment: 32
// ALIGN64: Name: .text
// ALIGN64: AddressAlignment: 64

int a[8];
int f(int x, int y) {
  a[0] = x * 0x12345 + y;
  a[1] = y * 0x2345 - x;
  a[2] = x ^ 0x34567;
  a[3] = y + 0x45678;
  a[4] = x - 0x56789;
  return a[5] + 0x6789a;
}
