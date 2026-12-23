// The dylib of mixed-main.mm, built for arm64.
#include "mixed.h"
#include <Block.h>

@implementation MixedBase
- (int)value {
  return 1;
}
- (int)twice {
  return 2 * [self value];
}
+ (instancetype)make {
  return [[self alloc] init];
}
@end

MixedShape::~MixedShape() {}
int MixedShape::sides() const {
  return 0;
}
MixedError::~MixedError() {}

void mixed_throw(int code) {
  MixedError e;
  e.code = code;
  throw e;
}

int mixed_call(const std::function<int(int)>& f, int v) {
  return f(v);
}

int mixed_sides(const MixedShape& s) {
  return s.sides();
}

MixedBlock mixed_block(int add) {
  __block int calls = 0;
  return (MixedBlock)Block_copy(^(int v) {
    return v + add + 100 * ++calls;
  });
}

int mixed_run(MixedBlock b, int v) {
  MixedBlock copy = (MixedBlock)Block_copy(b);
  int r = copy(v);

  Block_release(copy);
  return r;
}

void mixed_objc_throw(id object) {
  @throw object;
}
