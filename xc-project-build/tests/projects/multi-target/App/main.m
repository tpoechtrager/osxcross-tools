#import <Foundation/Foundation.h>
#import <Core/Core.h>
#import "util.h"

int main(void) {
    @autoreleasepool { NSLog(@"%d", util_twice([Core answer])); }
    return 0;
}
