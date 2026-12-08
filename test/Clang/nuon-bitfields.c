// Bit-fields are laid out as mgcc lays them out: one after another from the
// most significant bit, across the boundaries of their types, without their
// types aligning the structure. A zero-width bit-field starts the next field
// on a word. One 8, 16, 32 or 64 bits wide on a boundary of its width is an
// ordinary field, so a 64-bit one there aligns the structure. The sizes and
// the bytes below are mgcc's.
// RUN: clang --target=nuon -fsyntax-only %s
// RUN: clang --target=nuon -O1 -S -emit-llvm -o - %s | FileCheck %s

struct s2 { char c; unsigned char g:2; unsigned char h:7; short x:9; };
struct s3 { int a:30; int b:5; long long q:40; };
struct s7 { char c; int i:20; char d; long long z:3; unsigned w:31; unsigned v:2; };
struct z1 { char c; int :0; char d; };
struct z2 { char c:3; long long :0; char d:2; };
struct z3 { int a:3; long long :0; int b; };
struct f1 { char c; int f:32; };
struct r63 { unsigned long long f0:64; };
struct r44 { long long :64; short f1:5; };
struct f4 { char c; long long f:64; };

_Static_assert(sizeof(struct s2) == 4 && _Alignof(struct s2) == 4, "");
_Static_assert(sizeof(struct s3) == 12 && _Alignof(struct s3) == 4, "");
_Static_assert(sizeof(struct s7) == 12 && _Alignof(struct s7) == 4, "");
_Static_assert(sizeof(struct z1) == 8, "");
_Static_assert(sizeof(struct z2) == 8, "");
_Static_assert(sizeof(struct z3) == 8 && _Alignof(struct z3) == 4, "");
_Static_assert(sizeof(struct f1) == 8, "");
_Static_assert(sizeof(struct r63) == 8 && _Alignof(struct r63) == 8, "");
_Static_assert(sizeof(struct r44) == 16 && _Alignof(struct r44) == 8, "");
_Static_assert(sizeof(struct f4) == 12 && _Alignof(struct f4) == 4, "");

// mgcc: 09ffffc0
// CHECK: @a2 = {{.*}} { i8 9, i8 -1, i8 -1, i8 -64 }
struct s2 a2 = { 9, 3, 127, -1 };
// mgcc: fffffffe a2468acf 13400000
// CHECK: @a3 = {{.*}} { i8 -1, i8 -1, i8 -1, i8 -2, i8 -94, i8 70, i8 -118, i8 -49, i8 19, i8 64, [2 x i8] zeroinitializer }
struct s3 a3 = { -1, -11, 0x123456789aLL };
// mgcc: 01abcde0 02bfffff fff00000
// CHECK: @a7 = {{.*}} { i8 1, i8 -85, i8 -51, i8 -32, i8 2, i8 -65, i8 -1, i8 -1, i8 -1, i8 -16, [2 x i8] zeroinitializer }
struct s7 a7 = { 1, -0x54322, 2, -3, 0x7fffffff, 3 };
// mgcc: e0000000 c0000000
// CHECK: @b2 = {{.*}} { i8 -32, [3 x i8] zeroinitializer, i8 -64, [3 x i8] zeroinitializer }
struct z2 b2 = { .c = -1, .d = -1 };
// mgcc: 01ffffffff000000
// CHECK: @c1 = {{.*}} { i8 1, i8 -1, i8 -1, i8 -1, i8 -1, [3 x i8] zeroinitializer }
struct f1 c1 = { 1, -1 };
