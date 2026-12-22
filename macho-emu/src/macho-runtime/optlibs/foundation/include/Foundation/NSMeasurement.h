// In place of Darling's header, which is under the GPL: only what the built sources need, with the names and
// signatures of the SDK's header.
#import <Foundation/NSObject.h>
#import <Foundation/NSUnit.h>

@interface NSMeasurement<UnitType : NSUnit*> : NSObject <NSCopying>
@property(readonly, copy) UnitType unit;
@property(readonly) double doubleValue;
- (instancetype)initWithDoubleValue:(double)doubleValue unit:(UnitType)unit;
- (NSMeasurement*)measurementByConvertingToUnit:(NSUnit*)unit;
@end
