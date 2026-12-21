/* dispatch_mach (Mach channels, private calls of libdispatch) needs Mach ports, which the C library does not have
   (libdispatch is built without HAVE_MACH). AddressSanitizer's runtime wraps these two, so they exist: no channel is
   created. */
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
