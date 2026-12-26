#import <XCTest/XCTest.h>
#import "Greeter.h"

@interface HostTests : XCTestCase
@end

@implementation HostTests
- (void)testGreet {
  XCTAssertEqualObjects([[Greeter new] greet:@"a"], @"Hello a");
}
@end
