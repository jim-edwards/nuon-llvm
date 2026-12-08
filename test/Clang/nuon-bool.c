// <stdbool.h> gives the SDK's bool, a 4-byte enum, as mgcc has it: the NUON
// driver puts include/nuon/c (runtime/c/include, installed by
// utils/build-runtime.py) before clang's own headers.
// RUN: clang --target=nuon -### -fsyntax-only %s 2>&1 | FileCheck --check-prefix=ORDER %s
// ORDER: "-internal-isystem" "{{[^"]*}}include{{/|\\\\}}nuon{{/|\\\\}}c"
// ORDER-SAME: "-internal-isystem" "{{[^"]*}}clang{{/|\\\\}}{{[0-9]+}}{{/|\\\\}}include"
// RUN: clang --target=nuon -fsyntax-only %s
// RUN: clang --target=nuon -x c++ -fsyntax-only -DCXX %s

#include <stdbool.h>

#ifdef CXX
_Static_assert(sizeof(bool) == 1, "C++ keeps its own bool");
#else
struct S { bool a; char c; bool b; };
_Static_assert(sizeof(bool) == 4, "bool is the SDK's enum");
_Static_assert(sizeof(struct S) == 12, "");
_Static_assert(true == 1 && false == 0, "");
_Static_assert(__bool_true_false_are_defined, "");
#endif
