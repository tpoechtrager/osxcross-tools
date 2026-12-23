#include <cstdio>
#include <string>
#include <vector>
#include <stdexcept>
// Exceptions and containers work under ASan; then a read past the end of the vector's heap block.
int main(int argc, char** argv) {
  std::vector<int> v(10, 1);
  std::string s = "abc";
  try {
    throw std::runtime_error("caught");
  } catch (const std::exception& e) {
    std::puts(e.what());
  }
  std::printf("%zu %s\n", v.size(), s.c_str());
  int* d = v.data();
  std::puts("before");
  std::printf("%d\n", d[10 + argc - 1]);
  return 0;
}
