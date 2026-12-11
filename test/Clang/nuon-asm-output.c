// What clang -S writes assembles (as -save-temps needs): sections in the
// ELF form, .section rodata,"a",@progbits, keep the flags they give.
// RUN: clang --target=nuon -O2 -S %s -o %t.s
// RUN: clang --target=nuon -c %t.s -o %t.o
// RUN: llvm-readobj -S %t.o | FileCheck %s
// RUN: llvm-objdump -s -j rodata %t.o | FileCheck --check-prefix=DATA %s

// CHECK: Name: rodata
// CHECK-NEXT: Type: SHT_PROGBITS
// CHECK-NEXT: Flags [
// CHECK-NEXT: SHF_ALLOC
// CHECK-NEXT: ]

// DATA: 00000001 00000002 00000003 00000005

static const int tab[4] = {1, 2, 3, 5};
int f(int i) { return tab[i & 3]; }
