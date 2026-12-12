// Inlining weighs the copies it makes: a call outside a busy loop to a
// function called from elsewhere too is inlined only when the function is
// small for the number of copies. A function declared inline, the only
// call of a static function, calls in a loop that does nothing else, and
// -Os are as LLVM has them.
// RUN: clang --target=nuon -O2 -S -emit-llvm %s -o - | FileCheck %s
// RUN: clang --target=nuon -O2 -mllvm -nuon-inline-copy-penalty=0 -S -emit-llvm %s -o - | FileCheck --check-prefix=NONE %s

extern void draw(int, int);
extern int data[64];

// Medium-sized, called from six places.
static int sum(int n) {
  int s = 0;
  for (int i = 0; i < n; i++)
    s += data[i] * (i + 1) - (data[i] >> 2) + (s & 7);
  if (s < 0)
    s = -s;
  return s ^ (s >> 3);
}

// CHECK-LABEL: define {{.*}}@a(
// CHECK: call {{.*}}@sum(
// NONE-LABEL: define {{.*}}@a(
// NONE-NOT: call {{.*}}@sum(
int a(void) { return sum(3) + sum(5) + sum(7); }
int b(void) { return sum(4) + sum(6) + sum(8); }

// A loop that spends its time in the call: inlined.
// CHECK-LABEL: define {{.*}}@busy(
// CHECK-NOT: call {{.*}}@sum(
// CHECK: ret
int busy(int *v) {
  int t = 0;
  for (int i = 0; i < 16; i++)
    t += sum(v[i]);
  return t;
}

// A loop that calls elsewhere anyway: not.
// CHECK-LABEL: define {{.*}}@calls(
// CHECK: call {{.*}}@sum(
int calls(int *v) {
  int t = 0;
  for (int i = 0; i < 16; i++) {
    t += sum(v[i]);
    draw(i, t);
  }
  return t;
}

// The only call of a static function.
static int once(int n) { return sum(n) * 3 + data[n] - data[n + 1]; }
// CHECK-LABEL: define {{.*}}@c(
// CHECK-NOT: call {{.*}}@once(
int c(int n) { return once(n); }
