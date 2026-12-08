/* Functions defined in abi_callee.c and called from abi_caller.c. Building
   the two files with different compilers checks that their calling
   conventions agree. */
#include <stdarg.h>
extern void kprintf(const char *fmt, ...);

struct P { int x, y; };
struct T { short a; char b; };
struct Big { int a[12]; };
struct Mid { int a[9]; };

int f_many(int a, int b, int c, int d, int e, int f, int g, int h, int i,
           int j, int k, int l);
long long f_ll(int a, long long b, int c);
int f_split(int a, int b, int c, int d, int e, int f, int g, int h, int i,
            long long x, int y);
double f_dbl(double a, float b, int c);
struct P f_retp(int x, int y);
struct T f_rett(int a, int b);
int f_argp(struct P p, struct T t, int z);
int f_big(int a, struct Big w, int b);
int f_mid(int a, int b, struct Mid m, int c);
int f_chars(signed char a, unsigned char b, short c, unsigned short d);
signed char f_retc(int x);
unsigned short f_retus(int x);
long long f_var(int n, ...);
int f_var2(int a, double b, int c, int n, ...);
int f_callback(int (*f)(int, int), int x);
extern int g_counter;
extern char g_str[];
