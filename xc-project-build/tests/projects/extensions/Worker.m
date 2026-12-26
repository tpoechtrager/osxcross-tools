#import <Foundation/Foundation.h>

@interface Worker : NSObject <NSXPCListenerDelegate>
@end

@implementation Worker
- (BOOL)listener:(NSXPCListener *)listener
    shouldAcceptNewConnection:(NSXPCConnection *)connection {
  [connection resume];
  return YES;
}
@end

int main(void) {
  Worker *worker = [Worker new];
  NSXPCListener *listener = [NSXPCListener serviceListener];
  listener.delegate = worker;
  [listener resume];
  return 0;
}
