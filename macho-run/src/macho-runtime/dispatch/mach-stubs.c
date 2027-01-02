/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* dispatch_mach (Mach channels, private calls of libdispatch) needs the kernel's direct delivery of messages through
   kevent, which this libdispatch does not have (it is built without HAVE_MACH). AddressSanitizer's runtime wraps
   these two, so they exist: no channel is created. */
#include <stddef.h>

void* dispatch_mach_create(const char* label, void* queue, void* handler) {
  (void)label;
  (void)queue;
  (void)handler;
  return NULL;
}

void* dispatch_mach_create_f(const char* label, void* queue, void* context, void* handler) {
  (void)label;
  (void)queue;
  (void)context;
  (void)handler;
  return NULL;
}
