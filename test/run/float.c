/* Soft float through the C library helpers. */
extern void kprintf(const char *fmt, ...);
volatile float vf[] = {0.0f, 1.5f, -2.25f, 1e5f, 3.14159f};
volatile double vd[] = {0.0, 1.5, -2.25, 1e6, 2.718281828459045};

int main(void) {
  int i, j;
  for (i = 0; i < 5; i++)
    for (j = 0; j < 5; j++) {
      float a = vf[i], b = vf[j];
      double c = vd[i], d = vd[j];
      kprintf("%d %d %d %d", (int)(a + b), (int)(a * b), a < b, a == b);
      if (b != 0.0f) kprintf(" %d", (int)(a / b * 1000.0f));
      kprintf(" %d %d %d", (int)((c - d) * 100.0), c < d, c >= d);
      if (d != 0.0) kprintf(" %d", (int)(c / d * 1000.0));
      kprintf(" %d %u\n", (int)(float)c, (unsigned)(a > 0 ? a : -a));
    }
  for (i = -3; i < 4; i++) {
    double x = i * 0.75;
    float y = (float)x;
    kprintf("%d %d %d\n", (int)(x * 1000), (int)(y * y * 1000), (int)(unsigned)(i + 10) / 3);
  }
  return 0;
}
