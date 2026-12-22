#include <cstdio>

struct A { virtual ~A() {} virtual int f() { return 1; } };
struct B : A { int f() override { return 2; } };
struct C { virtual ~C() {} virtual int g() { return 3; } };

__attribute__((noinline)) A *make(int k) { return k ? new A : (A *)new B; }
__attribute__((noinline)) void *makec() { return new C; }

int main(int argc, char **argv) {
  std::printf("before\n");
  A *a = make(argc);
  B *b = static_cast<B *>(a);
  std::printf("%d\n", b->f());
  A *pa = static_cast<A *>(makec());
  std::printf("%d\n", pa->f());
  return 0;
}
