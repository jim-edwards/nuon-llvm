/* Byte, halfword and word memory access, arrays, structs, strings. */
#include <string.h>
extern void kprintf(const char *fmt, ...);

struct S { char c; short s; int i; char d[5]; long long l; };
struct S gs;
char buf[64];
short sh[9];
unsigned char ub[16];

static unsigned sum(const unsigned char *p, int n) {
  unsigned s = 0;
  while (n--) s = s * 31 + *p++;
  return s;
}

int main(void) {
  int i;
  for (i = 0; i < 64; i++) buf[i] = (char)(i * 7 - 50);
  for (i = 0; i < 9; i++) sh[i] = (short)(i * 4000 - 20000);
  for (i = 0; i < 16; i++) ub[i] = (unsigned char)(255 - i * 13);
  gs.c = -3; gs.s = -1234; gs.i = 99999; gs.l = -5;
  for (i = 0; i < 5; i++) gs.d[i] = 'a' + i;
  kprintf("%u %u %u\n", sum((unsigned char *)buf, 64),
          sum((unsigned char *)sh, 18), sum(ub, 16));
  for (i = 0; i < 64; i += 5) kprintf("%d ", buf[i]);
  for (i = 0; i < 9; i++) kprintf("%d ", sh[i]);
  for (i = 0; i < 16; i++) kprintf("%u ", ub[i]);
  kprintf("\n%d %d %d %c%c%c%c%c %d %d\n", gs.c, gs.s, gs.i, gs.d[0], gs.d[1],
          gs.d[2], gs.d[3], gs.d[4], (int)gs.l, (int)sizeof(struct S));
  {
    char local[13];
    const char *msg = "hello, nuon!";
    for (i = 0; msg[i]; i++) local[i] = msg[i] ^ 0x20;
    local[i] = 0;
    kprintf("%s %u\n", local, sum((unsigned char *)local, 12));
  }
  {
    /* Unaligned words, which the compiler copies in pieces. */
    char raw[16];
    unsigned v = 0x41424344, w;
    for (i = 0; i < 4; i++) {
      memset(raw, '.', 15);
      raw[15] = 0;
      memcpy(raw + i, &v, 4);
      memcpy(&w, raw + i, 4);
      kprintf("%s %x\n", raw, w);
    }
  }
  return 0;
}
