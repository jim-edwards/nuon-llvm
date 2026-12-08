#include <stdio.h>
#include "abi.h"
static int sub(int a, int b) { return a - b * 10; }
int main(void) {
  struct P p = f_retp(5, 9);
  struct T t = f_rett(-300, 65);
  struct Big w; struct Mid m; int i;
  long long r;
  char buf[40];
  for (i = 0; i < 12; i++) w.a[i] = i * i + 1;
  for (i = 0; i < 9; i++) m.a[i] = 100 - i;
  kprintf("many %d\n", f_many(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12));
  r = f_ll(-3, 0x123456789LL, 17);
  kprintf("ll %d %d\n", (int)(r >> 32), (int)r);
  kprintf("split %d\n", f_split(1, 2, 3, 4, 5, 6, 7, 8, 9, 0x700000008LL, 9));
  kprintf("dbl %d\n", (int)(f_dbl(2.5, 4.0f, 3) * 10));
  kprintf("retp %d %d rett %d %d\n", p.x, p.y, t.a, t.b);
  kprintf("argp %d\n", f_argp(p, t, 4));
  kprintf("big %d mid %d\n", f_big(1, w, 2), f_mid(1, 2, m, 3));
  {
    struct BF b = f_retbf(9);
    kprintf("retbf %d %d %d %d\n", b.c, b.g, b.h, b.s);
    kprintf("retbf %d %d\n", (int)(b.q >> 20), b.d);
    b.g = 1; b.h = 100; b.s = -200; b.q = 0x123456789aLL;
    kprintf("bf %d size %d %d\n", f_bf(b, 3), f_bfsize(), (int)sizeof(struct BF));
  }
  {
    struct BB b = f_retbb(7);
    kprintf("retbb %d %d %d %d\n", b.a, b.c, b.b[0], b.b[1]);
    b.a = true; b.b[0] = true; b.b[1] = false;
    kprintf("bb %d\n", f_bb(b));
  }
  kprintf("chars %d %d %d\n", f_chars(-5, 200, -1000, 60000), f_retc(50), f_retus(10000));
  p.x = 2; p.y = 5;
  r = f_var(1, 2, 0x100000003LL, p, 1.25, 6);
  kprintf("var %d %d\n", (int)(r >> 32), (int)r);
  kprintf("var2 %d\n", f_var2(4, 2.5, -6, 3, 11, 22, 33));
  sprintf(buf, "%d:%s:%x", -12, "ab", 0xbeef);
  kprintf("sprintf %s\n", buf);
  kprintf("callback %d\n", f_callback(sub, 4));
  kprintf("globals %d %s\n", g_counter, g_str);
  return 0;
}
