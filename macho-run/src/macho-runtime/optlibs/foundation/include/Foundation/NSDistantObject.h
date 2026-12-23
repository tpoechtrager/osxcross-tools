// In place of Darling's header, which is under the GPL: only what the built sources need.
#import <Foundation/NSProxy.h>

@class NSConnection;

@interface NSDistantObject : NSProxy
+ (id)proxyWithLocal:(id)target connection:(NSConnection*)connection;
@end
