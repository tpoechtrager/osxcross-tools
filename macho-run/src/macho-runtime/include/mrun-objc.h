/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* What the C library and libobjc.A.dylib tell each other. On Darwin libSystem is linked against libobjc; here a program
   without Objective-C runs without libobjc, so libobjc registers itself when it is loaded.
   The class structures of the objects that libSystem makes (dispatch queues, os_log handles, ...) are in the C
   library, so that a static object can point to its class. They stay zeroed until libobjc fills them in. */
#ifndef MRUN_OBJC_H
#define MRUN_OBJC_H
#include "mrun-ptrauth.h"
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>

struct mrun_os_class {
  const char* name;
  void* storage; /* five words, the size of a class of the modern runtime */
};

/* The C library's side: the classes, superclasses first, up to an entry without a name, and what the methods of the
   classes call (objc/os-objects.m). */
struct mrun_os_objects {
  const struct mrun_os_class* classes;
  void* (*retain)(void* obj);
  void (*release)(void* obj);
  unsigned long (*retain_count)(void* obj);
  bool (*retain_weak)(void* obj);
  bool (*allows_weak)(void* obj);
  size_t (*debug)(void* obj, char* buf, size_t size); /* dispatch objects */
  const char* (*queue_label)(void* queue);
  size_t (*data_size)(void* data);
  const void* (*data_bytes)(void* data);
};

/* libobjc's side. */
struct mrun_objc_hooks {
  void* (*retain)(void* obj);
  void (*release)(void* obj);
  void (*destruct)(void* obj); /* associated objects and weak references, before the memory is freed */
  void* (*pool_push)(void);
  void (*pool_pop)(void* pool);
};

/* NULL until libobjc is there (blocks/blocks-rt.c). */
extern const struct mrun_objc_hooks* mrun_objc_hooks;
/* dispatch/objc-classes.c */
const struct mrun_os_objects* mrun_objc_attach(const struct mrun_objc_hooks* hooks);

/* The head of every such object, as in libdispatch (os/object_private.h), and the counts of one that is never freed. */
struct mrun_os_object {
  const void* MRUN_ISA isa;
  int refs, xrefs;
};
#define MRUN_OS_OBJECT_STATIC(cls) {(cls), INT_MAX, INT_MAX}
/* log/os-log.c and system/libsystem-os.c */
extern void* mrun_class_os_log[5] __asm__("_OBJC_CLASS_$_OS_os_log");
extern void* mrun_class_xpc_object[5] __asm__("_OBJC_CLASS_$_OS_xpc_object");
extern void* mrun_class_xpc_dictionary[5] __asm__("_OBJC_CLASS_$_OS_xpc_dictionary");
extern void* mrun_class_xpc_error[5] __asm__("_OBJC_CLASS_$_OS_xpc_error");
#endif
