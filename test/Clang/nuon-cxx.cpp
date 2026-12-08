// C++ for NUON: libc++ from the compiler's tree, its C99 additions to the SDK
// headers, the SDK headers themselves as extern "C" (as the VM Labs C++
// compiler has them), static destructors registered with atexit, and the C++
// libraries linked before the SDK's.

// RUN: clang++ --target=nuon --sysroot=/sdk -ccc-install-dir %S/../Inputs/nuon_tree/bin -### %s -o prog.cof 2>&1 | FileCheck %s

// CHECK: "-cc1" "-triple" "nuon"
// CHECK-SAME: "-fno-use-cxa-atexit"
// CHECK-SAME: "-internal-isystem" "{{[^"]*}}nuon_tree{{/|\\\\}}bin{{/|\\\\}}..{{/|\\\\}}include{{/|\\\\}}nuon{{/|\\\\}}c++{{/|\\\\}}v1"
// CHECK-SAME: "-internal-isystem" "{{[^"]*}}nuon_tree{{/|\\\\}}bin{{/|\\\\}}..{{/|\\\\}}include{{/|\\\\}}c++{{/|\\\\}}v1"
// CHECK-SAME: "-internal-isystem" "{{[^"]*}}nuon_tree{{/|\\\\}}bin{{/|\\\\}}..{{/|\\\\}}include{{/|\\\\}}nuon{{/|\\\\}}c99"
// CHECK-SAME: "-internal-externc-isystem" "/sdk{{/|\\\\}}include"
// CHECK: nuon-ld{{(.exe)?}}"
// CHECK-SAME: "-L{{[^"]*}}nuon_tree{{/|\\\\}}bin{{/|\\\\}}..{{/|\\\\}}lib{{/|\\\\}}nuon"
// CHECK-SAME: "-lc++" "-lc++abi" "-lunwind" "-lc99" "-lm" "-lgcc" "-lc"

int main() {}
