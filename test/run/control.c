/* Control flow: switch, loops, conditionals, 64-bit compares. */
extern void kprintf(const char *fmt, ...);

static const char *name(int x) {
  switch (x) {
  case 0: return "zero";
  case 1: return "one";
  case 2: return "two";
  case 7: return "seven";
  case 100: return "hundred";
  case -5: return "minus five";
  default: return "other";
  }
}
static int collatz(unsigned n) { int s = 0; while (n != 1) { n = n & 1 ? 3 * n + 1 : n / 2; s++; } return s; }
static int cmp64(long long a, long long b) { return (a < b) * 4 + (a == b) * 2 + (a > b); }
static int ucmp64(unsigned long long a, unsigned long long b) { return (a < b) * 4 + (a == b) * 2 + (a > b); }

int main(void) {
  int i, total = 0;
  long long v[] = {0, 1, -1, 0x100000000LL, -0x100000000LL, 0x7fffffffffffffffLL};
  for (i = -6; i < 102; i += 3) kprintf("%s ", name(i % 9 == 0 ? i / 9 : i));
  kprintf("\n");
  for (i = 1; i < 30; i++) total += collatz(i);
  kprintf("%d\n", total);
  for (i = 0; i < 6; i++) {
    int j;
    for (j = 0; j < 6; j++) kprintf("%d%d", cmp64(v[i], v[j]), ucmp64(v[i], v[j]));
    kprintf("\n");
  }
  {
    long long a = 123456789012345LL, b = -987654321LL;
    long long q = a / b, m = a % b, p = a * b, s = a << 13, t = a >> 7;
    unsigned long long u = (unsigned long long)a >> 40;
    kprintf("%d %d %d %d %d %d %d %d %d %d %d\n", (int)q, (int)(q >> 32), (int)m,
            (int)p, (int)(p >> 32), (int)s, (int)(s >> 32), (int)t,
            (int)(t >> 32), (int)u, (int)(u >> 32));
  }
  return 0;
}
