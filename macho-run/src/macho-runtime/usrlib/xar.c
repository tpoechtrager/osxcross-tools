/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// /usr/lib/libxar.1.dylib for ld-classic of the Command Line Tools, which strip and other tools start for objects
// and archives. ld-classic links libxar for bitcode bundles only: no archive can be opened, so every call fails
// (a null pointer or -1) and nothing is added.
#define EXPORT __attribute__((visibility("default")))

EXPORT void* xar_open(void) { return 0; }
EXPORT int xar_close(void) { return -1; }
EXPORT void* xar_file_first(void) { return 0; }
EXPORT void* xar_file_next(void) { return 0; }
EXPORT void* xar_iter_new(void) { return 0; }
EXPORT void xar_iter_free(void) {}
EXPORT int xar_opt_set(void) { return -1; }
EXPORT void* xar_add_frombuffer(void) { return 0; }
EXPORT int xar_extract_tobuffersz(void) { return -1; }
EXPORT int xar_prop_create(void) { return -1; }
EXPORT const char* xar_prop_first(void) { return 0; }
EXPORT const char* xar_prop_next(void) { return 0; }
EXPORT int xar_prop_get(void) { return -1; }
EXPORT int xar_prop_set(void) { return -1; }
EXPORT int xar_prop_unset(void) { return -1; }
EXPORT void* xar_subdoc_first(void) { return 0; }
EXPORT void* xar_subdoc_next(void) { return 0; }
EXPORT void* xar_subdoc_new(void) { return 0; }
EXPORT const char* xar_subdoc_name(void) { return 0; }
