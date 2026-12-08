/* Definitions for nuon-h2i: tagged and tagless structures, unions and
   enums, nesting, bit-fields (unnamed ones too), a type local to a
   function, and one only seen with FOR_H2I. */
struct point { int x, y; };
typedef struct { short a; char b; long c; } anon_t;
struct big {
  char c;
  short s;
  int i;
  struct point p;
  struct point pts[3];
  char name[10];
  void *ptr;
  union { int u1; short u2; } u;
  unsigned flag1 : 1;
  unsigned flag2 : 3;
  int sf : 5;
  int : 3;
  unsigned long long ll;
  double d;
};
union un { int a; char b[6]; };
enum color { RED, GREEN = 5, BLUE, NEG = -2 };
typedef enum { ONE = 1, TWO } numbers;
struct cross { int a : 30; int b : 5; long long q : 40; };
static int fn(void) { struct local { int l; } x; x.l = 1; return x.l; }
struct { struct { int deep; } in; } anon_outer;
#ifdef FOR_H2I
struct only_h2i { int f; };
#endif
