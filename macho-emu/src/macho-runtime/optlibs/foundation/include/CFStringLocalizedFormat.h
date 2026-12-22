// In place of Darling's header, which is under the GPL: only what the built sources need.
// The functions are in compat.c.
#include <CoreFoundation/CFDictionary.h>
#include <CoreFoundation/CFString.h>

CFStringRef __CFStringCreateLocalizedFormat(CFStringRef format, CFDictionaryRef configuration);
CFDictionaryRef __CFStringGetLocalizedFormatConfiguration(CFStringRef string);
