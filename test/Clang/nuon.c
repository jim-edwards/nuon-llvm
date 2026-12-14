// Types, macros, ABI lowering and the link line of clang --target=nuon,
// following the VM Labs C compiler.
// RUN: clang --target=nuon -fsyntax-only %s
// RUN: clang --target=nuon -E -dM -x c /dev/null | FileCheck --check-prefix=DEFS %s
// RUN: clang --target=nuon -O1 -S -emit-llvm -o - %s | FileCheck --check-prefix=IR %s
// RUN: clang --target=nuon --sysroot=/sdk -ccc-install-dir %S/../Inputs/nuon_tree/bin -### %s -o prog.cof 2>&1 | FileCheck --check-prefix=LINK %s
// RUN: clang --target=nuon --sysroot=/sdk -ccc-install-dir %S/../Inputs/nuon_tree_sdkfix/bin -### %s -o prog.cof 2>&1 | FileCheck --check-prefix=SDKFIX %s

// DEFS-DAG: #define __nuon__ 1
// DEFS-DAG: #define __merlin__ 1
// DEFS-DAG: #define __BIG_ENDIAN__ 1
// DEFS-DAG: #define __SIZE_TYPE__ unsigned int
// DEFS-DAG: #define __WCHAR_TYPE__ unsigned short
// DEFS-DAG: #define __SIZEOF_LONG_DOUBLE__ 8
// DEFS-DAG: #define __USER_LABEL_PREFIX__ _

struct cd { char c; double d; };
struct cl { char c; long long l; };
struct cs { char c; short s; };
struct c1 { char c; };
struct __attribute__((packed)) p1 { char c; };
union u1 { char c; };
_Static_assert(sizeof(struct cd) == 16 && _Alignof(struct cd) == 8, "");
_Static_assert(sizeof(struct cl) == 16, "");
_Static_assert(sizeof(struct cs) == 4, "");
_Static_assert(sizeof(struct c1) == 4 && _Alignof(struct c1) == 4, "");
_Static_assert(sizeof(struct p1) == 1, "");
_Static_assert(sizeof(union u1) == 4, "");
_Static_assert(sizeof(long double) == 8 && sizeof(long) == 4, "");
_Static_assert((char)-1 < 0, "char is signed");

struct two { int a, b; };
struct big { int a[11]; };

// Structures are passed as words, large ones byval, and returned through a
// hidden pointer; char and short are extended.
// IR: define{{.*}} void @f(ptr{{.*}} sret(%struct.two){{.*}}, [2 x i32] %{{.*}}, ptr{{.*}} byval(%struct.big){{.*}}, i8 noundef signext %{{.*}}, i16 noundef zeroext %{{.*}})
struct two f(struct two t, struct big b, signed char c, unsigned short s) {
  t.a += b.a[0] + c + s;
  return t;
}

// Variable arguments sit in 4-byte slots, doubles included.
// IR-LABEL: define{{.*}} double @va(
// IR: getelementptr inbounds{{.*}} i8, ptr %{{.*}}, i32 8
#include <stdarg.h>
double va(int n, ...) {
  va_list ap;
  va_start(ap, n);
  double d = va_arg(ap, double);
  va_end(ap);
  return d;
}

// LINK: "-cc1" "-triple" "nuon"
// LINK-SAME: "-fcommon"
// LINK-SAME: "-internal-externc-isystem" "/sdk{{/|\\\\}}include"
// The start files are found in <sysroot>/lib when they are there.
// LINK: nuon-ld{{(.exe)?}}" "-e" "__start" "-T" "intdata=0x20100c00:0x80" "-R" "patches=0x807fc000:0x4000" "-B" "0x80010000" "-o" "prog.cof" "{{.*}}crt0.o"
// LINK-SAME: "-L/sdk{{/|\\\\}}lib" "{{.*}}.o" "-lgcc" "-lc" "-lrombios" "-lgcc"
// LINK-SAME: "{{.*}}crtend.o"
// With the runtime built, libsdkfix comes before the SDK libraries.
// SDKFIX: "{{.*}}.o" "{{[^"]*}}nuon_tree_sdkfix{{/|\\\\}}bin{{/|\\\\}}..{{/|\\\\}}lib{{/|\\\\}}nuon{{/|\\\\}}libsdkfix.a" "-lgcc" "-lc" "-lrombios" "-lgcc"
