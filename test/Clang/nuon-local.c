// -mlocal: code that runs from an MPE's local memory needs no cache line
// placement, and calls within the file take the 32-bit jsr form.
// RUN: clang --target=nuon -### -c %s 2>&1 | FileCheck --check-prefix=CACHE %s
// RUN: clang --target=nuon -mlocal -### -c %s 2>&1 | FileCheck --check-prefix=LOCAL %s
// RUN: clang --target=nuon -O2 -S -o - %s | FileCheck --check-prefix=CACHEASM %s
// RUN: clang --target=nuon -mlocal -O2 -S -o - %s | FileCheck --check-prefix=LOCALASM %s

// CACHE: "-nuon-cache=32"
// CACHE-NOT: "-nuon-local-code"
// LOCAL: "-nuon-cache=0"
// LOCAL-SAME: "-nuon-local-code"

// CACHEASM: .cache
// LOCALASM-NOT: .cache

// RUN: clang --target=nuon -mlocal -O2 -c -o %t.o %s
// RUN: llvm-objdump -d -r %t.o | FileCheck --check-prefix=LOCALOBJ %s
// LOCALOBJ: R_NUON_JMP_LOCAL _h
// LOCALOBJ-NOT: R_NUON_JMP_LOCAL _g

void g(int);
__attribute__((noinline)) void h(int x) { g(x * 3); }
void f(int x) {
  h(x + 1);
  g(x);
}
