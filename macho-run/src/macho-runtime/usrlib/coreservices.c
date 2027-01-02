/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// CoreServices.framework. Many programs name it in their link without using a symbol of it (curl for macOS). The rest is
// what command-line programs import: no application can be opened, and an event stream cannot be created.
#include <stddef.h>
#include <stdint.h>

#define EXPORT __attribute__((visibility("default")))

EXPORT int LSOpenCFURLRef(const void *url, const void **launched) {
  if (launched)
    *launched = NULL;
  return url ? -10814 : -50; // kLSApplicationNotFoundErr, paramErr
}

EXPORT void *FSEventStreamCreate(const void *allocator, void *callback, const void *context, const void *paths,
                                 uint64_t since, double latency, uint32_t flags) {
  (void)allocator;
  (void)callback;
  (void)context;
  (void)paths;
  (void)since;
  (void)latency;
  (void)flags;
  return NULL;
}

// There is no stream to call these with.
EXPORT unsigned char FSEventStreamStart(void *stream) {
  (void)stream;
  return 0;
}

EXPORT void FSEventStreamStop(void *stream) {
  (void)stream;
}

EXPORT void FSEventStreamInvalidate(void *stream) {
  (void)stream;
}

EXPORT void FSEventStreamRelease(void *stream) {
  (void)stream;
}

EXPORT void FSEventStreamSetDispatchQueue(void *stream, void *queue) {
  (void)stream;
  (void)queue;
}

EXPORT void FSEventStreamScheduleWithRunLoop(void *stream, void *loop, const void *mode) {
  (void)stream;
  (void)loop;
  (void)mode;
}

EXPORT int FSEventStreamGetDeviceBeingWatched(const void *stream) {
  (void)stream;
  return 0;
}

EXPORT uint64_t FSEventsGetCurrentEventId(void) {
  return 0;
}

EXPORT unsigned char FSEventsPurgeEventsForDeviceUpToEventId(int device, uint64_t event) {
  (void)device;
  (void)event;
  return 0;
}
