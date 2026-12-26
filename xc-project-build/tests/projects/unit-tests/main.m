#import "Greeter.h"

int main(void) {
  NSLog(@"%@", [[Greeter new] greet:@"world"]);
  return 0;
}
