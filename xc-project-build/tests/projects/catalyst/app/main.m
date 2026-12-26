#import <UIKit/UIKit.h>
#import <cfw/fw.h>
int statValue(void);
@interface Delegate : UIResponder <UIApplicationDelegate> @end
@implementation Delegate @end
int main(int argc, char **argv) {
  @autoreleasepool {
    return UIApplicationMain(argc, argv, nil, NSStringFromClass([Delegate class])) + [[FWThing new] value] + statValue();
  }
}
