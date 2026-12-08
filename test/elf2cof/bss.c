// A space-only section in a relocatable object is written out as zeros, in
// sequence with the other sections, as llama writes it: the VM Labs linker
// checks that each section's contents start where the previous ones end.
// RUN: clang --target=nuon -O2 -c %s -o %t.o
// RUN: nuon-elf2cof %t.o -o %t.cof
// RUN: %coffdump %t.cof | FileCheck %s

// CHECK: section 1 text
// CHECK: section 2 data paddr 00000000 vaddr 00000000 size 4 flags 00040040 relocs 0
// CHECK-NEXT: data 0000 00000007
// CHECK-NEXT: section 3 bss paddr 00000000 vaddr 00000000 size 40 flags 00040000 relocs 0
// CHECK-NEXT: data 0000 00000000000000000000000000000000
// CHECK-NEXT: data 0010 00000000000000000000000000000000
// CHECK-NEXT: data 0020 00000000000000000000000000000000
// CHECK-NEXT: data 0030 00000000000000000000000000000000
// CHECK-NEXT: section 4 rodata paddr 00000000 vaddr 00000000 size 10 flags 00040040 relocs 0
// CHECK-NEXT: data 0000 00000001000000020000000300000004

static int table[16];
static const int ro[4] = {1, 2, 3, 4};
int seven = 7;

int get(int i) { return table[i & 15] + seven + ro[i & 3]; }
void put(int i, int v) { table[i & 15] = v; }
