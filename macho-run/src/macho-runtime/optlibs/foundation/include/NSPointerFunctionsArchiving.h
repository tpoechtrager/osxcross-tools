/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// Archiving of pointer collections, in place of Darling's header of this name, which is under the GPL. Written from
// the documented behavior: only collections of objects with strong or weak memory can be archived.
#import <Foundation/NSCoder.h>
#import <Foundation/NSPointerFunctions.h>

// Stands in the archive of an NSPointerArray for a weak member, which decodes as NULL.
#define NSPointerFunctionsWeakMemberPlaceholder @""

static inline BOOL NSPointerFunctionsOptionsAreWeak(NSPointerFunctionsOptions options) {
  return (options & 0xff) == NSPointerFunctionsWeakMemory;
}

static inline BOOL NSPointerFunctionsOptionsAreArchivable(NSPointerFunctionsOptions options) {
  NSPointerFunctionsOptions memory = options & 0xff, personality = options & 0xff00;
  return (memory == NSPointerFunctionsStrongMemory || memory == NSPointerFunctionsWeakMemory) &&
         (personality == NSPointerFunctionsObjectPersonality || personality == NSPointerFunctionsObjectPointerPersonality);
}

// A weak member is archived only if the archive has the object anyway.
static inline void NSPointerFunctionsEncodeMember(NSCoder* coder, id member, BOOL weak) {
  if (weak && [coder allowsKeyedCoding])
    [coder encodeConditionalObject:member];
  else
    [coder encodeObject:member];
}

// Whether to decode the value number `index` of those that were encoded without a key, which the callers count. A
// keyed archive cannot be asked for them by name; the bound ends the loop over a damaged count.
static inline BOOL NSPointerFunctionsArchiveHasValue(NSCoder* coder, int index) {
  return index < 1 << 24;
}
