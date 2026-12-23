/* For an SDK without the CFNetwork headers, which Darling's NSURLError.h needs: the strings that the built sources
   define, and no error codes. No built source uses a code. */
#import <Foundation/NSObjCRuntime.h>

@class NSString;

FOUNDATION_EXPORT NSString *const NSURLErrorDomain;
FOUNDATION_EXPORT NSString *const NSURLErrorFailingURLErrorKey;
FOUNDATION_EXPORT NSString *const NSURLErrorFailingURLStringErrorKey;
FOUNDATION_EXPORT NSString *const NSErrorFailingURLStringKey;
FOUNDATION_EXPORT NSString *const NSURLErrorFailingURLPeerTrustErrorKey;
FOUNDATION_EXPORT NSString *const NSURLErrorBackgroundTaskCancelledReasonKey;
FOUNDATION_EXPORT NSString *const NSURLErrorNetworkUnavailableReasonKey;
