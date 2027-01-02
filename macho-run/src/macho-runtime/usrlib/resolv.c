/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// /usr/lib/libresolv.9.dylib for the programs of macOS that link it: the resolver is not available, so
// res_ninit fails. Clang and other tools of Xcode import some of these functions (for the
// network access of their remote caches) and do not use the result for a normal compile. Go programs import them for
// the lookups that getaddrinfo cannot do.
// The state is an opaque pointer here: the emulator has no name server to configure.
#define EXPORT __attribute__((visibility("default")))

EXPORT int res_9_ninit(void *state) {
  (void)state;
  return -1;
}

EXPORT int res_9_getservers(void *state, void *servers, int count) {
  (void)state;
  (void)servers;
  (void)count;
  return 0;
}

EXPORT void res_9_ndestroy(void *state) {
  (void)state;
}

EXPORT void res_9_nclose(void *state) {
  (void)state;
}

EXPORT int res_9_nsearch(void *state, const char *name, int class, int type, unsigned char *answer, int size) {
  (void)state;
  (void)name;
  (void)class;
  (void)type;
  (void)answer;
  (void)size;
  return -1;
}
