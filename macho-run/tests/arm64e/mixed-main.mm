// An arm64e program with an arm64 dylib (mixed-lib.mm): classes, exceptions, virtual functions and blocks in both
// directions, and every image once. Exits with the number of the check that failed.
#include "mixed.h"
#include <Block.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mach-o/dyld.h>
#include <set>
#include <string>

#define CHECK(n, cond) \
  do { \
    if (!(cond)) { \
      printf("check %d failed\n", n); \
      exit(n); \
    } \
  } while (0)

@interface Derived : MixedBase
@end
@implementation Derived
- (int)value {
  return 10 * [super value] + 5;
}
@end

@interface MixedBase (Extra)
- (int)extra;
@end
@implementation MixedBase (Extra)
- (int)extra {
  return 7;
}
@end

struct Triangle : MixedShape {
  int sides() const override {
    return 3;
  }
};

int main() {
  Derived* d = [Derived make];
  MixedBase* b = [MixedBase make];

  CHECK(1, [d value] == 15 && [d twice] == 30 && [b twice] == 2 && [b extra] == 7 && [d extra] == 7);
  CHECK(2, mixed_sides(Triangle()) == 3 && mixed_sides(MixedShape()) == 0);

  int caught = 0;
  try {
    mixed_throw(12);
  } catch (const MixedError& e) {
    caught = e.code;
  }
  CHECK(3, caught == 12);
  try {
    mixed_call([](int v) -> int { throw std::string(v, 'x'); }, 4);
  } catch (const std::string& s) {
    caught = (int)s.size();
  }
  CHECK(4, caught == 4);
  @try {
    mixed_objc_throw(d);
  } @catch (Derived* e) {
    caught = [e value];
  }
  CHECK(5, caught == 15);

  MixedBlock theirs = mixed_block(3);
  __block int sum = 0;

  CHECK(6, theirs(1) == 104 && theirs(1) == 204);
  CHECK(7, mixed_run(^(int v) {
             return sum += v;
           }, 9) == 9 &&
               sum == 9);
  Block_release(theirs);
  [d release];
  [b release];

  std::set<std::string> names;
  for (uint32_t i = 0; i < _dyld_image_count(); i++) {
    const char* name = _dyld_get_image_name(i);
    const char* leaf = strrchr(name, '/');

    CHECK(8, names.insert(leaf ? leaf + 1 : name).second);
  }
  CHECK(9, names.count("mixed.dylib") && names.count("libobjc.A.dylib") && names.count("libc++.1.dylib"));
  puts("done");
  return 0;
}
