/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// Coding of the text checking results, in place of Darling's header of this name, which is under the GPL. Written
// from what the callers need; the keys are our own, so archives of results are not those of macOS.
#import <Foundation/NSCoder.h>
#import <Foundation/NSRange.h>
#import <Foundation/NSSet.h>
#import <Foundation/NSString.h>
#import <objc/runtime.h>

static inline void NSTextCheckingResultEncodeRange(NSCoder* coder, NSRange range) {
  [coder encodeInteger:(NSInteger)range.location forKey:@"mrun.rangeLocation"];
  [coder encodeInteger:(NSInteger)range.length forKey:@"mrun.rangeLength"];
}

// NO if the archive has no range or a negative one.
static inline BOOL NSTextCheckingResultDecodeRange(NSCoder* coder, NSRange* range) {
  if (![coder containsValueForKey:@"mrun.rangeLocation"] || ![coder containsValueForKey:@"mrun.rangeLength"])
    return NO;
  NSInteger location = [coder decodeIntegerForKey:@"mrun.rangeLocation"];
  NSInteger length = [coder decodeIntegerForKey:@"mrun.rangeLength"];
  if (location < 0 || length < 0)
    return NO;
  *range = NSMakeRange((NSUInteger)location, (NSUInteger)length);
  return YES;
}

// The classes for decoding a member that must be of the class `expected`: the common property list classes too, so
// that a member of another kind reaches the caller's check and does not raise.
static inline NSSet* NSTextCheckingResultLenientClasses(Class expected) {
  return [NSSet setWithObjects:expected, objc_getClass("NSString"), objc_getClass("NSNumber"), objc_getClass("NSData"),
                               objc_getClass("NSDate"), objc_getClass("NSURL"), objc_getClass("NSArray"),
                               objc_getClass("NSDictionary"), nil];
}
