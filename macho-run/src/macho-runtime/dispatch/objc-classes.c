/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The Objective-C classes of the objects of libSystem (see mrun-objc.h). The class of a dispatch object is the head of its
   vtable (_OS_OBJECT_CLASS_HEADER in os/object_private.h), as in Apple's build of libdispatch: the first word of the
   object serves both. */
#include "internal.h"

/* No object has these two themselves. */
void* mrun_class_dispatch_object[5] __asm__("_OBJC_CLASS_$_OS_dispatch_object");
void* mrun_class_serial_executor[5] __asm__("_OBJC_CLASS_$_OS_dispatch_queue_serial_executor");

#define VTABLE(name) {"OS_dispatch_" #name, (void*)DISPATCH_VTABLE(name)}
static const struct mrun_os_class classes[] = {
  {"OS_object", (void*)&_os_object_vtable},
  {"OS_dispatch_object", mrun_class_dispatch_object},
  VTABLE(semaphore),
  VTABLE(group),
  VTABLE(queue_attr),
  VTABLE(io),
  VTABLE(operation),
  VTABLE(disk),
  VTABLE(source),
  VTABLE(queue),
  VTABLE(queue_concurrent),
  VTABLE(queue_global),
  {"OS_dispatch_queue_serial_executor", mrun_class_serial_executor},
  VTABLE(workloop),
  VTABLE(queue_serial),
  VTABLE(queue_main),
  VTABLE(queue_mgr),
  VTABLE(queue_runloop),
  VTABLE(data),
  VTABLE(data_empty),
  {"OS_os_log", mrun_class_os_log},
  {"OS_xpc_object", mrun_class_xpc_object},
  {"OS_xpc_dictionary", mrun_class_xpc_dictionary},
  {"OS_xpc_error", mrun_class_xpc_error},
  {0},
};

static size_t debug(void* obj, char* buf, size_t size) {
  return dx_debug((struct dispatch_object_s*)obj, buf, size);
}

static const struct mrun_os_objects os_objects = {
  .classes = classes,
  .retain = (void* (*)(void*))_os_object_retain,
  .release = (void (*)(void*))_os_object_release,
  .retain_count = (unsigned long (*)(void*))_os_object_retain_count,
  .retain_weak = (_Bool (*)(void*))_os_object_retain_weak,
  .allows_weak = (_Bool (*)(void*))_os_object_allows_weak_reference,
  .debug = debug,
  .queue_label = (const char* (*)(void*))dispatch_queue_get_label,
  .data_size = (size_t (*)(void*))dispatch_data_get_size,
  .data_bytes = (const void* (*)(void*))dispatch_data_get_flattened_bytes_4libxpc,
};

const struct mrun_os_objects* mrun_objc_attach(const struct mrun_objc_hooks* hooks) {
  /* The blocks on a worker or on the main queue run in an autorelease pool. */
  _dispatch_end_NSAutoReleasePool = hooks->pool_pop;
  __atomic_store_n(&_dispatch_begin_NSAutoReleasePool, hooks->pool_push, __ATOMIC_RELEASE);
  __atomic_store_n(&mrun_objc_hooks, hooks, __ATOMIC_RELEASE);
  return &os_objects;
}
