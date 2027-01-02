/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// The CoreFoundation functions that dsymutil imports to read the bundle identifier and version of the program
// for the Info.plist of a .dSYM. A program has no bundle here: CFBundleCreate fails, which dsymutil handles by
// writing no bundle values. The other functions exist for the import only (usrlib/foundation.c has the classes).
#include <stddef.h>
#include <stdlib.h>

#define EXPORT __attribute__((visibility("default")))

typedef const void* CFTypeRef;
typedef unsigned long CFTypeID;
typedef long CFIndex;
typedef unsigned char Boolean;

// The class pointer of a constant CFString literal; dsymutil only takes the address.
EXPORT char mrun_cfstring_class[64] __asm__("___CFConstantStringClassReference");
EXPORT CFTypeRef mrun_allocator_default __asm__("_kCFAllocatorDefault");

EXPORT CFTypeRef CFURLCreateFromFileSystemRepresentation(CFTypeRef alloc, const unsigned char* path, CFIndex length, Boolean dir) {
  (void)alloc;
  (void)path;
  (void)length;
  (void)dir;
  return malloc(1); // CFRelease frees it
}

EXPORT void CFRelease(CFTypeRef cf) {
  free((void*)cf);
}

EXPORT CFTypeRef CFBundleCreate(CFTypeRef alloc, CFTypeRef url) {
  (void)alloc;
  (void)url;
  return NULL;
}

EXPORT CFTypeRef CFBundleGetIdentifier(CFTypeRef bundle) {
  (void)bundle;
  return NULL;
}

EXPORT CFTypeRef CFBundleGetValueForInfoDictionaryKey(CFTypeRef bundle, CFTypeRef key) {
  (void)bundle;
  (void)key;
  return NULL;
}

EXPORT CFTypeID CFGetTypeID(CFTypeRef cf) {
  (void)cf;
  return 0;
}

EXPORT CFTypeID CFStringGetTypeID(void) {
  return 7;
}

EXPORT CFTypeRef CFCopyTypeIDDescription(CFTypeID id) {
  (void)id;
  return NULL;
}

EXPORT CFIndex CFStringGetLength(CFTypeRef s) {
  (void)s;
  return 0;
}

EXPORT CFIndex CFStringGetMaximumSizeForEncoding(CFIndex length, unsigned encoding) {
  (void)encoding;
  return length * 4 + 1;
}

EXPORT Boolean CFStringGetCString(CFTypeRef s, char* buffer, CFIndex size, unsigned encoding) {
  (void)s;
  (void)encoding;

  if (size > 0)
    *buffer = 0;
  return 0;
}
