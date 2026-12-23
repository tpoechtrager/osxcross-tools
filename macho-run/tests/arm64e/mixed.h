#import <objc/NSObject.h>
#include <functional>

@interface MixedBase : NSObject
- (int)value;
- (int)twice;
+ (instancetype)make;
@end

struct MixedShape {
  virtual ~MixedShape();
  virtual int sides() const;
};

struct MixedError {
  virtual ~MixedError();
  int code;
};

typedef int (^MixedBlock)(int);

void mixed_throw(int code);
int mixed_call(const std::function<int(int)>& f, int v);
int mixed_sides(const MixedShape& s);
MixedBlock mixed_block(int add);
int mixed_run(MixedBlock b, int v);
void mixed_objc_throw(id object);
