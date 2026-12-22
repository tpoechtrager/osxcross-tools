#include <cstdio>
int main() {
  int* p = new int[4];
  std::puts("before");
  delete p;
  return 0;
}
