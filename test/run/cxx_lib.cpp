// The C++ standard library (libc++) and what the VM Labs C++ compiler lacks.
// The expected output is the program's on the host: build it there with
// -DHOST.
#include <algorithm>
#include <array>
#include <cstdio>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <queue>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <typeinfo>
#include <unordered_map>
#include <variant>
#include <vector>

#ifdef HOST
#define kprintf printf
#else
extern "C" void kprintf(const char *fmt, ...);
#endif

std::vector<std::string> names = {"delta", "alpha", "charlie", "bravo"};
std::string greeting = std::string("hello, ") + "world";

struct Guard {
  const char *name;
  ~Guard() { kprintf("unwind %s\n", name); }
};

// A member is destroyed when its object's constructor throws.
struct Fragile {
  Guard member{"member"};
  explicit Fragile(int fail) {
    if (fail)
      throw std::runtime_error("fragile");
  }
};

struct Shape {
  virtual ~Shape() = default;
  virtual double area() const = 0;
};
struct Circle : Shape {
  double r;
  explicit Circle(double r) : r(r) {}
  double area() const override { return 3.0 * r * r; }
};
struct Box : Shape {
  double w, h;
  Box(double w, double h) : w(w), h(h) {}
  double area() const override { return w * h; }
};

static void print(const char *label, const std::vector<int> &v) {
  std::string s;
  for (int x : v)
    s += std::to_string(x) + " ";
  kprintf("%s: %s\n", label, s.c_str());
}

int main() {
  kprintf("%s, %d names\n", greeting.c_str(), (int)names.size());
  std::sort(names.begin(), names.end());
  for (const auto &n : names)
    kprintf("%s ", n.c_str());
  kprintf("\n");

  std::vector<int> v(10);
  std::iota(v.begin(), v.end(), 1);
  std::reverse(v.begin(), v.end());
  print("reversed", v);
  std::rotate(v.begin(), v.begin() + 3, v.end());
  print("rotated", v);
  std::sort(v.begin(), v.end(), std::greater<int>());
  print("sorted", v);
  kprintf("sum %d evens %d max %d found %d\n",
          std::accumulate(v.begin(), v.end(), 0),
          (int)std::count_if(v.begin(), v.end(),
                             [](int x) { return x % 2 == 0; }),
          *std::max_element(v.begin(), v.end()),
          (int)std::binary_search(v.rbegin(), v.rend(), 7));
  std::vector<int> sq;
  std::transform(v.begin(), v.begin() + 4, std::back_inserter(sq),
                 [](int x) { return x * x; });
  print("squares", sq);

  std::string s = "the quick brown fox";
  s.replace(s.find("quick"), 5, "slow");
  std::string_view sv(s);
  kprintf("string '%s' %d '%s' %d\n", s.c_str(), (int)s.size(),
          std::string(sv.substr(4, 4)).c_str(), (int)sv.find("fox"));
  std::string big(40, 'x');
  big += "!";
  kprintf("long string %d %d\n", (int)big.size(), big.back());

  std::map<std::string, int> counts;
  for (const char *w : {"b", "a", "c", "a", "b", "a"})
    counts[w]++;
  for (const auto &[k, n] : counts)
    kprintf("%s=%d ", k.c_str(), n);
  kprintf("\n");
  std::unordered_map<int, std::string> um = {{1, "one"}, {2, "two"}};
  um[3] = "three";
  kprintf("unordered %d %s %d\n", (int)um.size(), um.at(3).c_str(),
          (int)um.count(4));

  std::set<int> set = {5, 1, 4, 1, 3};
  std::list<int> lst(set.begin(), set.end());
  lst.push_front(0);
  std::deque<int> dq(lst.begin(), lst.end());
  dq.push_back(9);
  std::priority_queue<int> pq(dq.begin(), dq.end());
  kprintf("set %d list %d deque %d %d top %d\n", (int)set.size(),
          (int)lst.size(), dq.front(), dq.back(), pq.top());

  std::vector<std::unique_ptr<Shape>> shapes;
  shapes.push_back(std::make_unique<Circle>(2.0));
  shapes.push_back(std::make_unique<Box>(3.0, 4.5));
  double total = 0;
  for (const auto &p : shapes)
    total += p->area();
  char buf[32];
  std::snprintf(buf, sizeof buf, "%.2f", total);
  kprintf("area %s circle %d\n", buf,
          dynamic_cast<Circle *>(shapes[0].get()) != nullptr);
  std::shared_ptr<int> sp = std::make_shared<int>(5);
  std::weak_ptr<int> wp = sp;
  {
    std::shared_ptr<int> sp2 = sp;
    kprintf("shared %d %ld\n", *sp, sp.use_count());
  }
  sp.reset();
  kprintf("expired %d\n", (int)wp.expired());

  int base = 10;
  std::function<int(int)> add = [base](int x) { return x + base; };
  std::function<int(int)> twice = [&add](int x) { return add(add(x)); };
  kprintf("function %d %d\n", add(1), twice(1));

  std::optional<int> none, some = 4;
  std::variant<int, std::string> var = std::string("text");
  kprintf("optional %d %d variant %d %s\n", (int)none.has_value(),
          some.value_or(0), (int)var.index(),
          std::get<std::string>(var).c_str());
  auto [a, b, c] = std::make_tuple(1, 2.5, std::string("three"));
  std::array<int, 4> arr = {4, 3, 2, 1};
  kprintf("tuple %d %d %s array %d\n", a, (int)(b * 2), c.c_str(),
          (int)arr.size());

  long long big1 = 1234567890123LL;
  std::snprintf(buf, sizeof buf, "%lld", big1 * 3);
  kprintf("long long %s gcd %d\n", buf, std::gcd(84, 36));
  kprintf("typeid %s %s\n", typeid(int).name(), typeid(Circle).name());

  try {
    v.at(100) = 1;
  } catch (const std::out_of_range &) {
    kprintf("out_of_range\n");
  }
  try {
    (void)std::stoi("not a number");
  } catch (const std::invalid_argument &) {
    kprintf("invalid_argument\n");
  }
  try {
    Shape &ref = *shapes[1];
    (void)dynamic_cast<Circle &>(ref);
  } catch (const std::bad_cast &) {
    kprintf("bad_cast\n");
  }
  try {
    Fragile f(1);
  } catch (const std::exception &e) {
    kprintf("caught %s\n", e.what());
  }
  try {
    (void)std::get<int>(var);
  } catch (const std::bad_variant_access &) {
    kprintf("bad_variant_access\n");
  }
  return 0;
}
