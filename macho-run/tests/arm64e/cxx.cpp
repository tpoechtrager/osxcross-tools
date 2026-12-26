// Virtual functions, member function pointers, RTTI, exceptions and thread_local. Exits with the number of the check
// that failed.
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <typeinfo>
#include <vector>

#define CHECK(n, cond) \
  do { \
    if (!(cond)) { \
      printf("check %d failed\n", n); \
      exit(n); \
    } \
  } while (0)

struct Base {
  virtual ~Base() {
    destroyed++;
  }
  virtual int value() const = 0;
  virtual int twice() const {
    return 2 * value();
  }
  static int destroyed;
};
int Base::destroyed;

struct Other {
  virtual ~Other() {}
  virtual int other() {
    return 5;
  }
};

struct First : Base {
  int value() const override {
    return 1;
  }
};

struct Second : Other, virtual First {
  int value() const override {
    return 2;
  }
  int other() override {
    return 6;
  }
  int plain(int x) {
    return x + 1;
  }
};

struct Final final : Second {
  int twice() const override {
    return 40;
  }
};

__attribute__((noinline)) static int through(const Base& b) {
  return b.value() * 100 + b.twice();
}

static std::atomic<int> tlsDestroyed; // by several threads at once
struct Tls {
  int v = 3;
  ~Tls() {
    tlsDestroyed += v;
  }
};
thread_local Tls tls;
thread_local std::string name = "thread";

struct Guard {
  int& n;
  ~Guard() {
    n++;
  }
};

__attribute__((noinline)) static int raise(int depth, int& cleaned) {
  Guard g{cleaned};
  if (!depth)
    throw std::runtime_error("thrown");
  return raise(depth - 1, cleaned) + 1;
}

int main() {
  First f;
  Second s;
  Final e;

  CHECK(1, through(f) == 102 && through(s) == 204 && through(e) == 240);
  Other& o = s;
  CHECK(2, o.other() == 6 && dynamic_cast<Second*>(&o) == &s && dynamic_cast<Base*>(&o)->value() == 2);
  CHECK(3, typeid(o) == typeid(Second) && !dynamic_cast<Final*>(&o));

  int (Base::*vp)() const = &Base::twice;
  int (Second::*pp)(int) = &Second::plain;
  int (Other::*op)() = &Other::other;
  CHECK(4, (e.*vp)() == 40 && (s.*pp)(1) == 2 && (o.*op)() == 6);

  std::unique_ptr<Base> p(new Final);
  p.reset();
  CHECK(5, Base::destroyed == 1);

  int cleaned = 0, caught = 0;
  try {
    raise(4, cleaned);
  } catch (const std::logic_error&) {
    caught = 1;
  } catch (const std::exception& x) {
    caught = x.what() == std::string("thrown") ? 2 : 3;
  }
  CHECK(6, caught == 2 && cleaned == 5);
  try {
    (void)std::vector<int>().at(3);
  } catch (std::out_of_range&) {
    caught = 4;
  }
  CHECK(7, caught == 4);

  std::function<int(int)> fn = [&](int x) { return x + caught; };
  CHECK(8, fn(1) == 5);
  std::vector<std::string> words = {"b", "c", "a"};
  std::sort(words.begin(), words.end(), [](const std::string& a, const std::string& b) { return a > b; });
  CHECK(9, words[0] == "c" && words[2] == "a");

  std::mutex mu;
  int total = 0;
  std::vector<std::thread> threads;
  for (int i = 0; i < 4; i++)
    threads.emplace_back([&, i] {
      tls.v += i;
      name += "x";
      try {
        int n = 0;
        raise(i, n);
      } catch (std::exception&) {
        std::lock_guard<std::mutex> l(mu);
        total += tls.v + (int)name.size();
      }
    });
  for (auto& t : threads)
    t.join();
  CHECK(10, total == 4 * 3 + 6 + 4 * 7 && tlsDestroyed == 18);
  puts("done");
  return 0;
}
