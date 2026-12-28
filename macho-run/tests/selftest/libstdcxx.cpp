// A C++98 program that uses the libstdc++ 4.2.1 of the runtime: strings, containers, streams, files, exceptions, RTTI
// and threads with pthreads. It prints one line per check and the exit code is the number of failed checks.
#include <algorithm>
#include <cstdio>
#include <exception>
#include <fstream>
#include <iostream>
#include <map>
#include <new>
#include <pthread.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <typeinfo>
#include <vector>

static int failed;

static void check(const char* name, bool ok) {
  std::cout << (ok ? "ok   " : "FAIL ") << name << "\n";
  if (!ok)
    failed++;
}

struct Base {
  virtual ~Base() {}
};
struct Other {
  virtual ~Other() {}
  int x;
};
struct Derived : Base, Other {};

struct MyError : std::runtime_error {
  explicit MyError(const std::string& s) : std::runtime_error(s) {}
};

struct Guard {
  explicit Guard(int& count) : count(count) {}
  ~Guard() { count++; }
  int& count;
};

// Throws from the bottom of a chain of frames that own objects.
static __attribute__((noinline)) int deep(int n, int& destroyed) {
  Guard g(destroyed);
  if (n == 0)
    throw MyError("deep");
  return deep(n - 1, destroyed) + 1;
}

static void throwDouble() throw(int, std::bad_exception) { throw 1.5; }
static void rethrow() { throw; }

// The headers define the destructor of std::out_of_range inline, so the program has its own type_info for it. On arm64,
// Clang hides that copy and libc++abi does not match it with the one of the dylib. The base class has only one.
#ifdef __arm64__
typedef std::logic_error OutOfRange;
#else
typedef std::out_of_range OutOfRange;
#endif

static void exceptions() {
  bool caught = false;
  int destroyed = 0;
  try {
    deep(5, destroyed);
  } catch (const std::exception& e) { // a base class of MyError
    caught = std::string(e.what()) == "deep";
  }
  check("throw across frames, catch by base", caught && destroyed == 6);

  caught = false;
  try {
    try {
      throw MyError("inner");
    } catch (const std::runtime_error&) {
      throw;
    }
  } catch (const MyError& e) {
    caught = std::string(e.what()) == "inner";
  }
  check("rethrow", caught);

  caught = false;
  try {
    std::vector<int>().at(3);
  } catch (const OutOfRange&) { // thrown by the dylib
    caught = true;
  }
  check("out_of_range", caught);

  caught = false;
  try {
    volatile size_t size = static_cast<size_t>(-1) / 2;
    char* volatile p = new char[size];
    delete[] p;
  } catch (const std::bad_alloc&) {
    caught = true;
  }
  check("bad_alloc", caught);

  caught = false;
  try {
    throw new Derived;
  } catch (Other* o) { // the second base: the pointer changes
    caught = dynamic_cast<Derived*>(o) != 0;
    delete o;
  }
  check("catch a pointer to a base", caught);

  caught = false;
  std::set_unexpected(rethrow);
  try {
    throwDouble();
  } catch (const std::bad_exception&) {
    caught = true;
  }
  check("exception specification", caught);
  check("uncaught_exception", !std::uncaught_exception());
}

static int inits;
static int slowInit() {
  pthread_yield_np();
  return ++inits;
}
static void initOnce() {
  static int value = slowInit();
  (void)value;
}

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static int total, finished;

static void* worker(void* arg) {
  const long id = reinterpret_cast<long>(arg);
  int mine = 0;
  for (int i = 0; i < 200; i++) {
    std::ostringstream text;
    text << id << ' ' << i;
    int destroyed = 0;
    try {
      if (i & 1)
        throw MyError(text.str());
      deep(i % 5, destroyed);
    } catch (const MyError& e) {
      mine += (i & 1) ? text.str() == e.what() : destroyed == i % 5 + 1;
    }
  }
  initOnce();
  pthread_mutex_lock(&mutex);
  total += mine;
  finished++;
  pthread_cond_signal(&cond);
  pthread_mutex_unlock(&mutex);
  return 0;
}

static void threads() {
  const int count = 8;
  pthread_t t[count];
  for (long i = 0; i < count; i++)
    if (pthread_create(&t[i], 0, worker, reinterpret_cast<void*>(i)) != 0) {
      check("pthread_create", false);
      return;
    }
  pthread_mutex_lock(&mutex);
  while (finished < count)
    pthread_cond_wait(&cond, &mutex);
  pthread_mutex_unlock(&mutex);
  for (int i = 0; i < count; i++)
    pthread_join(t[i], 0);
  check("exceptions in threads", total == count * 200);
  check("static initialized once", inits == 1);
}

int main(int, char** argv) {
  std::string s = "hello";
  s += ", world";
  check("string", s == "hello, world" && s.find("world") == 7);

  std::vector<std::string> v;
  v.push_back("b");
  v.push_back("c");
  v.push_back("a");
  std::sort(v.begin(), v.end());
  check("vector sort", v[0] == "a" && v[2] == "c");

  std::map<std::string, int> m;
  for (int i = 0; i < 100; i++) {
    std::ostringstream key;
    key << i;
    m[key.str()] = i;
  }
  check("map", m.size() == 100 && m["42"] == 42);

  std::ostringstream os;
  os << 42 << ' ' << 3.5 << ' ' << std::hex << 255 << ' ' << std::string("s");
  check("ostringstream", os.str() == "42 3.5 ff s");

  std::istringstream is("17 2.25 word");
  int i;
  double d;
  std::string w;
  is >> i >> d >> w;
  check("istringstream", i == 17 && d == 2.25 && w == "word");

  std::wostringstream wos;
  wos << L"wide" << L' ' << 7;
  check("wostringstream", wos.str() == L"wide 7");

  const std::string path = std::string(argv[0]) + ".tmp";
  {
    std::ofstream out(path.c_str());
    out << "line1\nline2\n";
  }
  std::ifstream in(path.c_str());
  std::string l1, l2;
  std::getline(in, l1);
  std::getline(in, l2);
  check("fstream", l1 == "line1" && l2 == "line2");
  std::remove(path.c_str());

  Base* b = new Derived;
  check("rtti", dynamic_cast<Other*>(b) && typeid(*b) == typeid(Derived));
  delete b;
  bool caught = false;
  try {
    Base base;
    Base& ref = base;
    (void)dynamic_cast<Derived&>(ref);
  } catch (const std::bad_cast&) {
    caught = true;
  }
  check("bad_cast", caught);

  exceptions();
  threads();

  std::cout << "libstdcxx: done, " << failed << " failed" << std::endl;
  return failed;
}
