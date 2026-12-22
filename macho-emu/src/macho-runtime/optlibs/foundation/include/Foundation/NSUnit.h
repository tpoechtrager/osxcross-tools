// In place of Darling's header, which is under the GPL: only what the built sources need, with the names and
// signatures of the SDK's header.
#import <Foundation/NSObject.h>

@class NSString;

@interface NSUnitConverter : NSObject
- (double)baseUnitValueFromValue:(double)value;
- (double)valueFromBaseUnitValue:(double)baseUnitValue;
@end

@interface NSUnit : NSObject <NSCopying>
@property(readonly, copy) NSString* symbol;
@end

@interface NSDimension : NSUnit
@property(readonly, copy) NSUnitConverter* converter;
@end

@interface NSUnitInformationStorage : NSDimension
@property(class, readonly, copy) NSUnitInformationStorage* bytes;
@end

@interface NSUnitTemperature : NSDimension
@end

@interface NSUnitVolume : NSDimension
@property(class, readonly, copy) NSUnitVolume* kiloliters;
@end
