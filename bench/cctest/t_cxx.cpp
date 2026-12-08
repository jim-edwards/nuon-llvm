/*
 * cctest: C++. Classes, virtual and multiple inheritance, templates,
 * exceptions, RTTI and static construction, as far as the VM Labs C++
 * compiler (mg++, GCC 2.95) has them. No standard library: mg++ and clang++
 * come with different ones.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <new>
#include <typeinfo>
#include "cctest.h"

namespace {

class Counter {
public:
  Counter() : count_(0) {}
  explicit Counter(int start) : count_(start) {}
  Counter &operator++() {
    ++count_;
    return *this;
  }
  Counter operator+(const Counter &o) const { return Counter(count_ + o.count_); }
  bool operator<(const Counter &o) const { return count_ < o.count_; }
  int get() const { return count_; }
  static int instances;

private:
  int count_;
};
int Counter::instances = 3;

struct Point {
  int x, y;
  Point(int x_, int y_) : x(x_), y(y_) {}
  Point operator-() const { return Point(-x, -y); }
  int &operator[](int i) { return i ? y : x; }
};

int twice(int &r) { return r *= 2; }
int overloaded(int) { return 1; }
int overloaded(double) { return 2; }
int overloaded(const char *) { return 3; }
int defaults(int a, int b = 10, int c = 100) { return a + b + c; }

} // namespace

extern "C" u32 t_cxx_class(void) {
  u32 h = HASH0;
  Counter a, b(5);
  int i, v = opaques(21);
  for (i = 0; i < 7; i++)
    ++a;
  h = mix(h, (a + b).get());
  h = mix(h, (u32)(a < b) | (u32)(b < a) << 1);
  h = mix(h, Counter::instances);
  Point p(3, -4), q = -p;
  q[1] += 10;
  h = mix(h, (u32)q.x ^ (u32)q.y << 8);
  twice(v);
  h = mix(h, (u32)v);
  h = mix(h, (u32)(overloaded(1) | overloaded(1.0) << 2 | overloaded("x") << 4));
  h = mix(h, (u32)(defaults(1) + defaults(1, 2) + defaults(1, 2, 3)));
  return h;
}

namespace {

class Shape {
public:
  Shape(int id) : id_(id) {}
  virtual ~Shape() {}
  virtual int area() const = 0;
  virtual int sides() const { return 0; }
  int id() const { return id_; }

private:
  int id_;
};

class Rect : public Shape {
public:
  Rect(int id, int w, int h) : Shape(id), w_(w), h_(h) {}
  int area() const { return w_ * h_; }
  int sides() const { return 4; }

protected:
  int w_, h_;
};

class Square : public Rect {
public:
  Square(int id, int s) : Rect(id, s, s) {}
  int area() const { return Rect::area() + 1; }
};

class Tri : public Shape {
public:
  Tri(int id, int b, int h) : Shape(id), b_(b), h_(h) {}
  int area() const { return b_ * h_ / 2; }
  int sides() const { return 3; }

private:
  int b_, h_;
};

/* Multiple and virtual inheritance. */
struct Named {
  virtual ~Named() {}
  virtual int name_len() const { return 4; }
  int tag;
};

struct Base {
  int base_value;
  Base() : base_value(100) {}
  virtual ~Base() {}
  virtual int which() const { return 1; }
};

struct Left : virtual Base {
  int left;
  Left() : left(10) {}
  int which() const { return 2; }
};

struct Right : virtual Base {
  int right;
  Right() : right(20) {}
};

struct Diamond : Left, Right, Named {
  int own;
  Diamond() : own(30) { tag = 7; }
  int name_len() const { return 7; }
};

int sum_diamond(Base &b) { return b.base_value + b.which(); }
int via_right(Right &r) { return r.right + r.base_value; }
int via_named(Named &n) { return n.name_len() * 10 + n.tag; }

} // namespace

extern "C" u32 t_cxx_virtual(void) {
  u32 h = HASH0;
  Shape *shapes[4];
  int i;
  shapes[0] = new Rect(1, 3, 4);
  shapes[1] = new Square(2, 5);
  shapes[2] = new Tri(3, 6, 7);
  shapes[3] = new Square(4, opaques(2));
  for (i = 0; i < 4; i++) {
    h = mix(h, (u32)shapes[i]->area());
    h = mix(h, (u32)shapes[i]->sides() | (u32)shapes[i]->id() << 8);
  }
  for (i = 0; i < 4; i++)
    delete shapes[i];
  Diamond d;
  h = mix(h, (u32)sum_diamond(d));
  h = mix(h, (u32)via_right(d));
  h = mix(h, (u32)via_named(d));
  h = mix(h, (u32)(d.left + d.right + d.own));
  Left *lp = &d;
  h = mix(h, (u32)lp->which());
  return h;
}

namespace {

template <class T, int N> class Ring {
public:
  Ring() : head_(0), size_(0) {}
  void push(const T &v) {
    data_[(head_ + size_) % N] = v;
    if (size_ < N)
      size_++;
    else
      head_ = (head_ + 1) % N;
  }
  T sum() const {
    T s = T();
    for (int i = 0; i < size_; i++)
      s = s + data_[(head_ + i) % N];
    return s;
  }
  int size() const { return size_; }

private:
  T data_[N];
  int head_, size_;
};

template <class T> T maximum(T a, T b) { return a < b ? b : a; }
template <class T> struct Traits {
  static int bits() { return (int)sizeof(T) * 8; }
};
template <> struct Traits<char> {
  static int bits() { return -8; }
};

template <int N> struct Factorial {
  enum { value = N * Factorial<N - 1>::value };
};
template <> struct Factorial<0> {
  enum { value = 1 };
};

} // namespace

extern "C" u32 t_cxx_template(void) {
  u32 h = HASH0;
  Ring<int, 5> ri;
  Ring<double, 3> rd;
  Ring<Counter, 4> rc;
  int i;
  for (i = 0; i < 12; i++) {
    ri.push(i * i);
    rd.push(i * 0.5);
    rc.push(Counter(i));
  }
  h = mix(h, (u32)ri.sum());
  h = mixd(h, rd.sum());
  h = mix(h, (u32)rc.sum().get());
  h = mix(h, (u32)ri.size() | (u32)rd.size() << 8);
  h = mix(h, (u32)maximum(3, opaques(9)));
  h = mixd(h, maximum(2.5, -1.0));
  h = mix(h, (u32)Traits<int>::bits() ^ (u32)Traits<char>::bits() ^
                 (u32)Traits<short>::bits() << 8);
  h = mix(h, (u32)Factorial<10>::value);
  return h;
}

namespace {

struct Error {
  int code;
  Error(int c) : code(c) {}
  virtual ~Error() {}
  virtual int kind() const { return 1; }
};

struct BadInput : Error {
  BadInput(int c) : Error(c) {}
  int kind() const { return 2; }
};

int destroyed;

struct Guard {
  int id;
  Guard(int i) : id(i) {}
  ~Guard() { destroyed = destroyed * 10 + id; }
};

void thrower(int how) {
  Guard g(how);
  if (how == 1)
    throw 42;
  if (how == 2)
    throw Error(7);
  if (how == 3)
    throw BadInput(9);
  if (how == 4)
    throw 2.5;
}

int catcher(int how) {
  try {
    Guard outer(5);
    thrower(how);
    return 0;
  } catch (int i) {
    return 100 + i;
  } catch (BadInput &b) {
    return 200 + b.code * 10 + b.kind();
  } catch (Error &e) {
    return 300 + e.code * 10 + e.kind();
  } catch (...) {
    return 400;
  }
}

int rethrower(int how) {
  try {
    try {
      thrower(how);
    } catch (Error &e) {
      e.code += 1000;
      throw;
    }
  } catch (Error &e) {
    return e.code;
  } catch (int i) {
    return -i;
  }
  return -1;
}

} // namespace

extern "C" u32 t_cxx_except(void) {
  u32 h = HASH0;
  int i;
  for (i = 0; i < 5; i++) {
    destroyed = 0;
    h = mix(h, (u32)catcher(opaques(i)));
    h = mix(h, (u32)destroyed);
  }
  for (i = 1; i < 4; i++)
    h = mix(h, (u32)rethrower(opaques(i)));
  return h;
}

extern "C" u32 t_cxx_rtti(void) {
  u32 h = HASH0;
  Shape *s = new Square(9, 3);
  Shape *t = new Tri(8, 2, 2);
  Rect *r = dynamic_cast<Rect *>(s);
  Rect *r2 = dynamic_cast<Rect *>(t);
  Diamond d;
  Base *b = &d;
  Named *n = dynamic_cast<Named *>(b);
  h = mix(h, (u32)(r != 0) | (u32)(r2 != 0) << 1 | (u32)(n != 0) << 2);
  if (r)
    h = mix(h, (u32)r->area());
  if (n)
    h = mix(h, (u32)n->tag);
  h = mix(h, (u32)(typeid(*s) == typeid(Square)) |
                 (u32)(typeid(*t) == typeid(Square)) << 1 |
                 (u32)(typeid(*s) != typeid(Rect)) << 2 |
                 (u32)(typeid(int) == typeid(int)) << 3);
  /* A failing cast. (Not to a reference: the bad_cast that throws aborts
     with mg++'s runtime.) */
  {
    Error e(1);
    Error *ep = &e;
    BadInput b(2);
    Error *bp = &b;
    h = mix(h, (u32)(dynamic_cast<BadInput *>(ep) == 0) |
                   (u32)(dynamic_cast<BadInput *>(bp) != 0) << 1);
  }
  delete s;
  delete t;
  return h;
}

namespace {

int construction_log;

struct Logged {
  int id;
  Logged(int i) : id(i) { construction_log = construction_log * 10 + i; }
  ~Logged() { construction_log = construction_log * 10 + id + 5; }
};

Logged global_a(1);
Logged global_b(2);

struct WithMembers {
  Logged first, second;
  WithMembers() : first(3), second(4) {}
};

struct Pod {
  int a, b;
};

typedef int Pod::*PodMember;
typedef int (Counter::*CounterMethod)() const;

} // namespace

extern "C" u32 t_cxx_ctor(void) {
  u32 h = HASH0;
  /* The global objects were built before main, in order. */
  h = mix(h, (u32)construction_log);
  construction_log = 0;
  {
    WithMembers w;
    h = mix(h, (u32)construction_log);
  }
  h = mix(h, (u32)construction_log);
  {
    union {
      char bytes[sizeof(Logged)];
      int align;
    } buf;
    Logged *p = new (buf.bytes) Logged(7);
    h = mix(h, (u32)p->id);
    p->~Logged();
    h = mix(h, (u32)construction_log);
  }
  {
    int *ints = new int[10];
    for (int i = 0; i < 10; i++)
      ints[i] = i * 3;
    h = mix(h, (u32)ints[9]);
    delete[] ints;
  }
  Pod pod;
  pod.a = 11;
  pod.b = 22;
  PodMember pm = &Pod::b;
  h = mix(h, (u32)(pod.*pm));
  Counter c(41);
  CounterMethod m = &Counter::get;
  h = mix(h, (u32)(c.*m)());
  return h;
}

/*---------------------------------------------------------------------------
 * Benchmarks.
 *-------------------------------------------------------------------------*/

namespace {

struct Op {
  virtual ~Op() {}
  virtual s32 apply(s32 x) const = 0;
};
struct AddOp : Op {
  s32 k;
  AddOp(s32 k_) : k(k_) {}
  s32 apply(s32 x) const { return x + k; }
};
struct XorOp : Op {
  s32 k;
  XorOp(s32 k_) : k(k_) {}
  s32 apply(s32 x) const { return x ^ k; }
};
struct ShiftOp : Op {
  s32 apply(s32 x) const { return (s32)((u32)x << 1 | (u32)x >> 31); }
};

} // namespace

extern "C" u32 b_cxx_virtual(u32 n) {
  AddOp a(7);
  XorOp x(0x5a5a);
  ShiftOp s;
  const Op *ops[3] = {&a, &x, &s};
  s32 v = 1;
  for (u32 r = 0; r < n; r++)
    for (int i = 0; i < 64; i++)
      v = ops[(i + (int)r) % 3]->apply(v);
  return (u32)v;
}

namespace {

template <class T> struct Vec2 {
  T x, y;
  Vec2() : x(), y() {}
  Vec2(T a, T b) : x(a), y(b) {}
  Vec2 operator+(const Vec2 &o) const { return Vec2(x + o.x, y + o.y); }
  Vec2 operator*(T k) const { return Vec2(x * k, y * k); }
  T dot(const Vec2 &o) const { return x * o.x + y * o.y; }
};

template <class T>
T accumulate(const Vec2<T> *v, int n, const Vec2<T> &d) {
  T s = T();
  for (int i = 0; i < n; i++)
    s += (v[i] + d).dot(v[(i + 1) % n] * (T)2);
  return s;
}

} // namespace

extern "C" u32 b_cxx_template(u32 n) {
  Vec2<s32> vi[16];
  Vec2<float> vf[16];
  u32 h = HASH0;
  for (int i = 0; i < 16; i++) {
    vi[i] = Vec2<s32>(i, 16 - i);
    vf[i] = Vec2<float>(i * 0.5f, 1.0f - i * 0.25f);
  }
  for (u32 r = 0; r < n; r++) {
    h = mix(h, (u32)accumulate(vi, 16, Vec2<s32>((s32)r, 1)));
    h = mixf(h, accumulate(vf, 16, Vec2<float>(0.5f, (float)(r & 7))));
  }
  return h;
}
