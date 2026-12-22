// In place of Darling's header, which is under the GPL: only what the built sources need.
// The functions are in compat.c.
#include <CoreFoundation/CFNotificationCenter.h>

void _CFDistributedAddObserver(const void* observer, CFNotificationCallback callBack, CFStringRef name,
                               CFStringRef object, CFNotificationSuspensionBehavior behavior);
void _CFDistributedRemoveObserver(const void* observer, CFStringRef name, CFStringRef object);
void _CFDistributedPost(CFStringRef name, CFStringRef object, CFDictionaryRef userInfo, Boolean immediately);
void _CFDistributedSetSuspended(Boolean suspended);
Boolean _CFDistributedIsSuspended(void);
