// C++ language features in the subset the VM Labs C++ compiler (GCC 2.95)
// has: classes, inheritance, virtual functions, templates, static
// construction, RTTI and exceptions. The output must match what the program
// prints when built with mg++.
#include <typeinfo>
extern "C" void kprintf(const char *fmt, ...);

static int order[8], norder;

struct Global {
  int v;
  Global(int x) : v(x) { order[norder++] = x; }
  ~Global() {}
};
Global g1(1), g2(2);
static Global g3(3);

// Single inheritance, virtual functions, construction and destruction order.
struct Base {
  int id;
  Base(int i) : id(i) { kprintf("Base(%d)\n", id); }
  virtual ~Base() { kprintf("~Base(%d)\n", id); }
  virtual int area() const { return 0; }
  virtual const char *kind() const { return "base"; }
  int twice() const { return 2 * area(); }
};

struct Rect : Base {
  int w, h;
  Rect(int i, int w_, int h_) : Base(i), w(w_), h(h_) { kprintf("Rect\n"); }
  ~Rect() { kprintf("~Rect\n"); }
  int area() const { return w * h; }
  const char *kind() const { return "rect"; }
};

struct Square : Rect {
  Square(int i, int s) : Rect(i, s, s) {}
  const char *kind() const { return "square"; }
};

// Multiple inheritance: calls through the second base adjust this.
struct Named {
  const char *name;
  Named(const char *n) : name(n) {}
  virtual ~Named() {}
  virtual const char *getName() const { return name; }
};

struct Widget : Base, Named {
  int extra;
  Widget(int i) : Base(i), Named("widget"), extra(i * 10) {}
  const char *getName() const { return extra > 50 ? "big widget" : name; }
  int area() const { return extra; }
};

// Pure virtual functions and an abstract base.
struct Visitor {
  virtual ~Visitor() {}
  virtual int visit(int x) = 0;
};
struct Doubler : Visitor {
  int visit(int x) { return 2 * x; }
};
struct Squarer : Visitor {
  int visit(int x) { return x * x; }
};

// Templates.
template <class T> T maxOf(T a, T b) { return a > b ? a : b; }

template <class T, int N> struct Stack {
  T items[N];
  int top;
  Stack() : top(0) {}
  void push(T x) { items[top++] = x; }
  T pop() { return items[--top]; }
  bool empty() const { return top == 0; }
};

template <class T> struct Traits {
  static const char *name() { return "other"; }
};
template <> struct Traits<int> {
  static const char *name() { return "int"; }
};

// Operator overloading and references.
struct Vec {
  int x, y;
  Vec(int a, int b) : x(a), y(b) {}
  Vec operator+(const Vec &o) const { return Vec(x + o.x, y + o.y); }
  Vec &operator+=(const Vec &o) {
    x += o.x;
    y += o.y;
    return *this;
  }
  bool operator==(const Vec &o) const { return x == o.x && y == o.y; }
  int operator[](int i) const { return i ? y : x; }
};

void bump(int &r) { r += 100; }

// Arrays of objects with constructors and destructors.
struct Counted {
  static int live;
  int n;
  Counted() : n(++live) {}
  ~Counted() { --live; }
};
int Counted::live = 0;

// Pointers to members.
struct Point {
  int x, y;
  int sum() const { return x + y; }
  int diff() const { return x - y; }
};

// Exceptions.
struct Error {
  int code;
  Error(int c) : code(c) {}
  virtual ~Error() {}
  virtual const char *what() const { return "error"; }
};
struct IOError : Error {
  IOError(int c) : Error(c) {}
  const char *what() const { return "io error"; }
};

struct Guard {
  const char *name;
  Guard(const char *n) : name(n) {}
  ~Guard() { kprintf("unwind %s\n", name); }
};

int depth(int n) {
  Guard g(n == 0 ? "depth0" : n == 1 ? "depth1" : "depth2");
  if (n == 0)
    throw IOError(5);
  return depth(n - 1) + 1;
}

// mg++ neither destroys a constructed member when a constructor throws nor
// survives it; cxx_lib.cpp has that case.
struct Fragile {
  int n;
  Fragile(int fail) : n(fail) {
    if (fail)
      throw Error(9);
  }
};

int counter() {
  static int calls = 0;
  return ++calls;
}

namespace outer {
namespace inner {
int value() { return 42; }
}
int value() { return 7; }
}

int pick(int a) { return a; }
int pick(int a, int b) { return a * b; }
int withDefault(int a, int b = 5) { return a + b; }

int main() {
  kprintf("globals %d %d %d order %d %d %d\n", g1.v, g2.v, g3.v, order[0],
          order[1], order[2]);

  {
    Rect r(1, 3, 4);
    Square s(2, 5);
    Base *shapes[2];
    shapes[0] = &r;
    shapes[1] = &s;
    for (int i = 0; i < 2; i++)
      kprintf("%s area %d twice %d\n", shapes[i]->kind(), shapes[i]->area(),
              shapes[i]->twice());
  }

  Base *b = new Square(3, 6);
  kprintf("heap %s %d\n", b->kind(), b->area());
  delete b;

  Widget w(4);
  Named *n = &w;
  Base *wb = &w;
  kprintf("widget %s %d %d\n", n->getName(), wb->area(), w.extra);
  Widget w2(7);
  n = &w2;
  kprintf("widget %s\n", n->getName());

  Doubler d;
  Squarer sq;
  Visitor *vs[2];
  vs[0] = &d;
  vs[1] = &sq;
  for (int i = 0; i < 2; i++)
    kprintf("visit %d\n", vs[i]->visit(9));

  kprintf("max %d %d\n", maxOf(3, 8), (int)(maxOf(2.5, 1.5) * 10));
  Stack<int, 4> st;
  for (int i = 1; i <= 3; i++)
    st.push(i * 11);
  while (!st.empty())
    kprintf("pop %d\n", st.pop());
  kprintf("traits %s %s\n", Traits<int>::name(), Traits<char>::name());

  Vec a(1, 2), c(10, 20);
  Vec e = a + c;
  e += a;
  kprintf("vec %d %d %d %d\n", e.x, e.y, e == Vec(12, 24), e[1]);
  int r = 5;
  bump(r);
  kprintf("ref %d\n", r);

  Counted *arr = new Counted[4];
  kprintf("array %d %d\n", Counted::live, arr[3].n);
  delete[] arr;
  kprintf("array after %d\n", Counted::live);

  Point p;
  p.x = 9;
  p.y = 4;
  int Point::*field = &Point::y;
  int (Point::*method)() const = &Point::diff;
  kprintf("members %d %d %d\n", p.*field, (p.*method)(),
          (p.*(&Point::sum))());

  Base *bs = new Square(5, 2);
  Rect *rp = dynamic_cast<Rect *>(bs);
  Widget *wp = dynamic_cast<Widget *>(bs);
  kprintf("dynamic_cast %d %d\n", rp != 0, wp != 0);
  kprintf("typeid %d %d %d\n", typeid(*bs) == typeid(Square),
          typeid(*bs) == typeid(Rect), typeid(int) == typeid(int));
  Named *nw = &w;
  Base *cross = dynamic_cast<Base *>(nw);
  kprintf("cross %d\n", cross == wb);
  delete bs;

  try {
    kprintf("depth %d\n", depth(2));
  } catch (IOError &x) {
    kprintf("caught io %d %s\n", x.code, x.what());
  }
  try {
    throw IOError(3);
  } catch (Error &x) {
    kprintf("caught base %d %s\n", x.code, x.what());
  }
  try {
    throw 42;
  } catch (const char *) {
    kprintf("wrong\n");
  } catch (int v) {
    kprintf("caught int %d\n", v);
  }
  try {
    try {
      throw Error(1);
    } catch (Error &x) {
      x.code = 2;
      throw;
    }
  } catch (Error &x) {
    kprintf("rethrown %d\n", x.code);
  }
  try {
    Fragile f(1);
  } catch (Error &x) {
    kprintf("ctor threw %d\n", x.code);
  }
  try {
    throw "text";
  } catch (...) {
    kprintf("caught all\n");
  }

  counter();
  counter();
  kprintf("static local %d\n", counter());
  kprintf("namespaces %d %d\n", outer::value(), outer::inner::value());
  kprintf("overloads %d %d %d %d\n", pick(3), pick(3, 4), withDefault(1),
          withDefault(1, 2));
  return 0;
}
