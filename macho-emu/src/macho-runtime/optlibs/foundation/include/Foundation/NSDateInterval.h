// In place of Darling's header, which is under the GPL: only what the built sources need, with the names and
// signatures of the SDK's header.
#import <Foundation/NSDate.h>
#import <Foundation/NSObject.h>

@interface NSDateInterval : NSObject <NSCopying>
@property(readonly, copy) NSDate* startDate;
@property(readonly, copy) NSDate* endDate;
- (instancetype)initWithStartDate:(NSDate*)startDate endDate:(NSDate*)endDate;
@end
