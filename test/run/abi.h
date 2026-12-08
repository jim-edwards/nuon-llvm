/* Functions defined in abi_callee.c and called from abi_caller.c. Building
   the two files with different compilers checks that their calling
   conventions agree. */
#include <stdarg.h>
#include <stdbool.h>
extern void kprintf(const char *fmt, ...);

struct P { int x, y; };
struct T { short a; char b; };
struct Big { int a[12]; };
struct Mid { int a[9]; };
/* Bit-fields packed across their types' boundaries, as mgcc packs them. */
struct BF { char c; unsigned g:2; unsigned char h:7; int s:9; int :0;
            long long q:40; char d; };
/* bool is the SDK's 4-byte enum in both compilers. */
struct BB { bool a; char c; bool b[2]; };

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
int f_bf(struct BF b, int z);
struct BF f_retbf(int x);
int f_bfsize(void);
int f_bb(struct BB b);
struct BB f_retbb(int x);
int f_chars(signed char a, unsigned char b, short c, unsigned short d);
signed char f_retc(int x);
unsigned short f_retus(int x);
long long f_var(int n, ...);
int f_var2(int a, double b, int c, int n, ...);
int f_callback(int (*f)(int, int), int x);
extern int g_counter;
extern char g_str[];
