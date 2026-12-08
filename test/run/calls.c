/* Calls: many arguments, 64-bit values, structs, recursion, varargs,
   function pointers. */
#include <stdarg.h>
extern void kprintf(const char *fmt, ...);

struct P { int x, y; };
struct Big { int a[12]; };
struct C { char c; };

int many(int a, int b, int c, int d, int e, int f, int g, int h, int i, int j,
         int k, int l) {
  return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i +
         10 * j + 11 * k + 12 * l;
}
long long ll(int a, long long b, int c) { return b * a + c; }
int after(int a, struct Big w, int b) { return a + w.a[0] + w.a[11] + b; }
int split(int a, int b, int c, int d, int e, int f, int g, int h, int i,
          long long x, int y) {
  return (int)(x >> 32) + (int)x + y + i;
}
struct P mkp(int x, int y) { struct P p; p.x = x; p.y = y; return p; }
int usep(struct P p, struct C c) { return p.x * 100 + p.y + c.c; }
struct Big mkbig(int base) {
  struct Big b; int i;
  for (i = 0; i < 12; i++) b.a[i] = base + i;
  return b;
}
int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
int vsum(int n, ...) {
  va_list ap; int s = 0;
  va_start(ap, n);
  while (n--) s += va_arg(ap, int);
  va_end(ap);
  return s;
}
long long vmix(int n, ...) {
  va_list ap; long long s = 0; struct P p;
  va_start(ap, n);
  s += va_arg(ap, int);
  s += va_arg(ap, long long);
  p = va_arg(ap, struct P);
  s += p.x - p.y;
  s += (long long)va_arg(ap, double);
  va_end(ap);
  return s;
}
static int add1(int x) { return x + 1; }
static int dbl(int x) { return x * 2; }
int (*ops[])(int) = {add1, dbl};

int main(void) {
  struct Big b = mkbig(5);
  struct P p = mkp(3, 4);
  struct C c; int i;
  long long r = ll(3, 0x100000001LL, -2);
  c.c = 9;
  kprintf("%d\n", many(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12));
  kprintf("%d %d\n", (int)(r >> 32), (int)r);
  kprintf("%d %d\n", after(1, b, 2), split(0, 0, 0, 0, 0, 0, 0, 0, 7, 0x500000006LL, 8));
  kprintf("%d %d %d\n", p.x, p.y, usep(p, c));
  kprintf("%d %d\n", fib(20), vsum(5, 1, 2, 3, 4, 5));
  r = vmix(4, 10, 0x300000000LL, p, 2.75);
  kprintf("%d %d\n", (int)(r >> 32), (int)r);
  for (i = 0; i < 2; i++) kprintf("%d ", ops[i](21));
  kprintf("\n");
  return 0;
}
