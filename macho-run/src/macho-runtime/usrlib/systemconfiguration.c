/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// SystemConfiguration.framework: every build of curl for macOS links it and asks for the proxy settings before it
// uses them from elsewhere. There is no configuration database here: no dictionary.
#define EXPORT __attribute__((visibility("default")))

EXPORT const void* SCDynamicStoreCopyProxies(const void* store) {
  (void)store;
  return 0;
}
