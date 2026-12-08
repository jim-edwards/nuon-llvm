#include "abi.h"
int g_counter = 7;
char g_str[] = "callee";
int f_many(int a, int b, int c, int d, int e, int f, int g, int h, int i,
           int j, int k, int l) {
  return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i +
         10 * j + 11 * k + 12 * l;
}
long long f_ll(int a, long long b, int c) { return b * a + c; }
int f_split(int a, int b, int c, int d, int e, int f, int g, int h, int i,
            long long x, int y) {
  return a + i + (int)(x >> 32) * 1000 + (int)x + y * 7;
}
double f_dbl(double a, float b, int c) { return a * b + c; }
struct P f_retp(int x, int y) { struct P p; p.x = x * 3; p.y = y - 1; return p; }
struct T f_rett(int a, int b) { struct T t; t.a = a; t.b = b; return t; }
int f_argp(struct P p, struct T t, int z) { return p.x * 1000 + p.y * 100 + t.a * 10 + t.b + z; }
int f_big(int a, struct Big w, int b) { return a + w.a[0] * 3 + w.a[11] * 5 + b * 7; }
int f_mid(int a, int b, struct Mid m, int c) { return a + b * 2 + m.a[0] + m.a[8] * 3 + c * 11; }
int f_bf(struct BF b, int z) {
  return b.c + b.g * 10 + b.h * 100 + b.s * 1000 + (int)(b.q >> 20) + b.d * 7 + z;
}
struct BF f_retbf(int x) {
  struct BF b;
  b.c = x; b.g = x + 1; b.h = x * 3; b.s = -x * 5; b.q = (long long)x << 30; b.d = -x;
  return b;
}
int f_bfsize(void) { return sizeof(struct BF); }
int f_bb(struct BB b) { return b.a * 1000 + b.c * 10 + b.b[0] * 2 + b.b[1] + sizeof(b); }
struct BB f_retbb(int x) {
  struct BB b;
  b.a = x > 0; b.c = x; b.b[0] = false; b.b[1] = true;
  return b;
}
int f_chars(signed char a, unsigned char b, short c, unsigned short d) { return a * 1000000 + b * 10000 + c * 3 + d; }
signed char f_retc(int x) { return (signed char)(x * 3); }
unsigned short f_retus(int x) { return (unsigned short)(x * 7); }
long long f_var(int n, ...) {
  va_list ap; long long s = n;
  struct P p;
  va_start(ap, n);
  s += va_arg(ap, int) * 10;
  s += va_arg(ap, long long);
  p = va_arg(ap, struct P);
  s += p.x * 3 + p.y;
  s += (long long)(va_arg(ap, double) * 100);
  s += va_arg(ap, int);
  va_end(ap);
  return s;
}
/* The named arguments before the last one are passed in registers. */
int f_var2(int a, double b, int c, int n, ...) {
  va_list ap; int s = a * 1000 + (int)(b * 10) * 100 + c * 7 + n;
  va_start(ap, n);
  while (n--)
    s = s * 3 + va_arg(ap, int);
  va_end(ap);
  return s;
}
int f_callback(int (*f)(int, int), int x) { return f(x, x + 1) + f(x * 2, 3); }
