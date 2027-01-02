/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// The part of SystemConfiguration that programs use to read the proxy settings (Python's urllib, for example).
// The emulator has none, so the dictionary is empty.
#include <CoreFoundation/CoreFoundation.h>

#define EXPORT __attribute__((visibility("default")))
#define KEY(name) EXPORT const CFStringRef kSCPropNetProxies##name = CFSTR(#name);

KEY(ExceptionsList)
KEY(ExcludeSimpleHostnames)
KEY(FTPEnable)
KEY(FTPPassive)
KEY(FTPPort)
KEY(FTPProxy)
KEY(GopherEnable)
KEY(GopherPort)
KEY(GopherProxy)
KEY(HTTPEnable)
KEY(HTTPPort)
KEY(HTTPProxy)
KEY(HTTPSEnable)
KEY(HTTPSPort)
KEY(HTTPSProxy)
KEY(ProxyAutoConfigEnable)
KEY(ProxyAutoConfigURLString)
KEY(ProxyAutoDiscoveryEnable)
KEY(RTSPEnable)
KEY(RTSPPort)
KEY(RTSPProxy)
KEY(SOCKSEnable)
KEY(SOCKSPort)
KEY(SOCKSProxy)

EXPORT CFDictionaryRef SCDynamicStoreCopyProxies(const void* store) {
  (void)store;
  return CFDictionaryCreate(NULL, NULL, NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
}
