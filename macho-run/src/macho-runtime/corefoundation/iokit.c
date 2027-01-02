/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// IOKit.framework for a computer whose registry has no entries: a search or a path finds nothing, as on macOS for one
// that does not exist, and there are no power sources. The results are those of macOS 27.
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

EXPORT CFMutableDictionaryRef IORegistryEntryIDMatching(uint64_t entryID) {
  CFMutableDictionaryRef d =
      CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  CFNumberRef value = CFNumberCreate(NULL, kCFNumberSInt64Type, &entryID);

  if (d && value) {
    CFDictionarySetValue(d, CFSTR("IORegistryEntryID"), value);
  }

  if (value) {
    CFRelease(value);
  }

  return d;
}

// No path leads to an entry.
EXPORT mach_port_t IORegistryEntryFromPath(mach_port_t port, const char* path) {
  (void)port;
  (void)path;
  return MACH_PORT_NULL;
}

// There is no entry, so every port that a caller passes for one, or for a connection to one, is not valid.
EXPORT kern_return_t IORegistryEntryGetParentEntry(mach_port_t entry, const char* plane, mach_port_t* parent) {
  (void)entry;
  (void)plane;
  (void)parent;
  return MACH_SEND_INVALID_DEST;
}

EXPORT kern_return_t IOServiceOpen(mach_port_t service, mach_port_t task, uint32_t type, mach_port_t* connection) {
  (void)service;
  (void)task;
  (void)type;
  (void)connection;
  return MACH_SEND_INVALID_DEST;
}

EXPORT kern_return_t IOServiceClose(mach_port_t connection) {
  (void)connection;
  return MACH_SEND_INVALID_DEST;
}

EXPORT kern_return_t IOConnectCallMethod(mach_port_t connection, uint32_t selector, const uint64_t* input,
                                         uint32_t inputCount, const void* inputStruct, size_t inputStructSize,
                                         uint64_t* output, uint32_t* outputCount, void* outputStruct,
                                         size_t* outputStructSize) {
  (void)connection;
  (void)selector;
  (void)input;
  (void)inputCount;
  (void)inputStruct;
  (void)inputStructSize;
  (void)output;
  (void)outputCount;
  (void)outputStruct;
  (void)outputStructSize;
  return MACH_SEND_INVALID_DEST;
}

EXPORT kern_return_t IOConnectCallStructMethod(mach_port_t connection, uint32_t selector, const void* inputStruct,
                                               size_t inputStructSize, void* outputStruct, size_t* outputStructSize) {
  return IOConnectCallMethod(connection, selector, NULL, 0, inputStruct, inputStructSize, NULL, NULL, outputStruct,
                             outputStructSize);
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
