#import <Foundation/Foundation.h>

@interface ShareHandler : NSObject <NSExtensionRequestHandling>
@end

@implementation ShareHandler
- (void)beginRequestWithExtensionContext:(NSExtensionContext *)context {
  [context completeRequestReturningItems:context.inputItems
                       completionHandler:nil];
}
@end
