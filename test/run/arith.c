/* Integer arithmetic, shifts, compares and conversions. */
extern void kprintf(const char *fmt, ...);

volatile int vi[] = {0, 1, -1, 7, -7, 100, -100, 0x7fffffff, (int)0x80000000,
                     12345, -54321, 31, 32, 0x55aa55aa};
volatile unsigned vu[] = {0, 1, 0xffffffffu, 7, 100, 0x80000000u, 3000000000u,
                          0x12345678u, 31};
#define N(a) (sizeof(a) / sizeof((a)[0]))

int main(void) {
  unsigned i, j;
  for (i = 0; i < N(vi); i++)
    for (j = 0; j < N(vi); j++) {
      int a = vi[i], b = vi[j];
      unsigned ua = a, ub = b;
      kprintf("%d %d: %d %d %d %d %d %d %d", a, b, (int)(ua + ub),
              (int)(ua - ub), (int)(ua * ub), a & b, a | b, a ^ b, ~a);
      kprintf(" %d%d%d%d%d%d", a < b, a <= b, a > b, a >= b, a == b, a != b);
      if (b != 0 && !(a == (int)0x80000000 && b == -1))
        kprintf(" %d %d", a / b, a % b);
      if ((unsigned)b < 32)
        kprintf(" %d %d %u", (int)(ua << b), a >> b, ua >> b);
      kprintf("\n");
    }
  for (i = 0; i < N(vu); i++)
    for (j = 0; j < N(vu); j++) {
      unsigned a = vu[i], b = vu[j];
      kprintf("%u %u: %u %u %u", a, b, a + b, a - b, a * b);
      kprintf(" %d%d%d%d", a < b, a <= b, a > b, a >= b);
      if (b)
        kprintf(" %u %u", a / b, a % b);
      kprintf(" %d %d %u %u\n", (signed char)a, (short)a, (unsigned char)a,
              (unsigned short)a);
    }
  return 0;
}
