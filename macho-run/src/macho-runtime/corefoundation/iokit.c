// IOKit.framework for a computer whose registry has no entries: a search finds nothing, as on macOS for a class that does
// not exist, and there are no power sources. The results are those of macOS 27.
#include <CoreFoundation/CoreFoundation.h>
#include <mach/mach.h>

#define EXPORT __attribute__((visibility("default")))

enum { BadArgument = (int)0xe00002c2 }; // kIOReturnBadArgument

EXPORT const mach_port_t kIOMasterPortDefault = MACH_PORT_NULL;
EXPORT const mach_port_t kIOMainPortDefault = MACH_PORT_NULL;

// The functions below take the default port, so that is the port that the caller gets.
EXPORT kern_return_t IOMasterPort(mach_port_t bootstrap, mach_port_t* port) {
  (void)bootstrap;
  *port = MACH_PORT_NULL;
  return KERN_SUCCESS;
}

EXPORT kern_return_t IOMainPort(mach_port_t bootstrap, mach_port_t* port) {
  return IOMasterPort(bootstrap, port);
}

EXPORT CFMutableDictionaryRef IOServiceMatching(const char* name) {
  CFMutableDictionaryRef d =
      CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  CFStringRef value = name ? CFStringCreateWithCString(NULL, name, kCFStringEncodingUTF8) : NULL;

  if (d && value) {
    CFDictionarySetValue(d, CFSTR("IOProviderClass"), value);
  } else if (d) {
    CFRelease(d);
    d = NULL;
  }

  if (value) {
    CFRelease(value);
  }

  return d;
}

// The search functions release MATCHING.
EXPORT kern_return_t IOServiceGetMatchingServices(mach_port_t port, CFDictionaryRef matching, mach_port_t* iterator) {
  (void)port;

  if (!matching) {
    return BadArgument;
  }

  CFRelease(matching);
  *iterator = MACH_PORT_NULL;
  return KERN_SUCCESS;
}

EXPORT mach_port_t IOServiceGetMatchingService(mach_port_t port, CFDictionaryRef matching) {
  mach_port_t none = MACH_PORT_NULL;

  IOServiceGetMatchingServices(port, matching, &none);
  return none;
}

EXPORT mach_port_t IOIteratorNext(mach_port_t iterator) {
  (void)iterator;
  return MACH_PORT_NULL;
}

EXPORT kern_return_t IOObjectRelease(mach_port_t object) {
  return object ? MACH_SEND_INVALID_DEST : KERN_SUCCESS;
}

EXPORT kern_return_t IORegistryEntryCreateCFProperties(mach_port_t entry, CFMutableDictionaryRef* properties,
                                                       CFAllocatorRef allocator, uint32_t options) {
  (void)entry;
  (void)properties;
  (void)allocator;
  (void)options;
  return MACH_SEND_INVALID_DEST;
}

EXPORT CFTypeRef IORegistryEntryCreateCFProperty(mach_port_t entry, CFStringRef key, CFAllocatorRef allocator,
                                                 uint32_t options) {
  (void)entry;
  (void)key;
  (void)allocator;
  (void)options;
  return NULL;
}

// The snapshot of the power sources is opaque to the caller; it is their list here.
EXPORT CFTypeRef IOPSCopyPowerSourcesInfo(void) {
  return CFArrayCreate(NULL, NULL, 0, &kCFTypeArrayCallBacks);
}

EXPORT CFArrayRef IOPSCopyPowerSourcesList(CFTypeRef info) {
  return info ? CFRetain(info) : NULL;
}

EXPORT CFDictionaryRef IOPSGetPowerSourceDescription(CFTypeRef info, CFTypeRef source) {
  (void)info;
  (void)source;
  return NULL;
}
