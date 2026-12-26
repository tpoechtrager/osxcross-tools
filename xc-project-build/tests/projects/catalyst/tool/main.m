#import <Foundation/Foundation.h>
#import <cfw/fw.h>
int statValue(void);
int main(void) {
  @autoreleasepool {
    printf("%d %d %d\n", [[FWThing new] value], statValue(), (int)NSProcessInfo.processInfo.isMacCatalystApp);
  }
  return 0;
}
