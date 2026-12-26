/*
 * Copyright (c) 2011-2014 Apple Inc. All rights reserved.
 *
 * @APPLE_APACHE_LICENSE_HEADER_START@
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 * @APPLE_APACHE_LICENSE_HEADER_END@
 */
// The classes of the objects that libSystem makes, after object.m and data.m of libdispatch (changed for macho-run).
// What the methods call comes from the C library through struct mrun_os_objects, and objc-runtime.c moves the classes
// into the storage that the objects point to. The objects have one external reference count, that of libdispatch,
// which dispatch_retain, -retain, objc_retain and CFRetain all change.
// os/object.h declares the class OS_object with default visibility.
#define OS_object OS_object_of_sdk
#include <dispatch/dispatch.h>
#undef OS_object
#include <objc/NSObject.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <stdio.h>
#include "../include/mrun-objc.h"

const struct mrun_os_objects* _mrun_objc_os_objects(void) __attribute__((visibility("hidden")));
void _objc_fatal(const char* fmt, ...) __attribute__((noreturn));
#define OS (_mrun_objc_os_objects())

// Hidden: the classes that a program links against are those of libSystem.
#define CLASS(name, super, ...) \
  __attribute__((visibility("hidden"))) @interface name : super __VA_ARGS__ \
  @end

#pragma clang diagnostic ignored "-Wdeprecated-implementations"
#pragma clang diagnostic ignored "-Wobjc-missing-super-calls"

static id string_with(const char* format, const char* a, const char* b) {
  Class nsstring = objc_lookUpClass("NSString"); // of Foundation
  char buf[2304];
  snprintf(buf, sizeof buf, format, a, b);
  return ((id(*)(Class, SEL, const char*))objc_msgSend)(nsstring, @selector(stringWithUTF8String:), buf);
}

static id debug_description(id obj) {
  char buf[2048];
  OS->debug(obj, buf, sizeof buf);
  return string_with("<%s: %s>", object_getClassName(obj), buf);
}

#define COUNTED_BY_LIBDISPATCH \
  -(id)retain { return (id)OS->retain(self); } \
  -(oneway void)release { OS->release(self); } \
  -(NSUInteger)retainCount { return OS->retain_count(self); } \
  -(BOOL)retainWeakReference { return OS->retain_weak(self); } \
  -(BOOL)allowsWeakReference { return OS->allows_weak(self); }

CLASS(OS_object, NSObject)
@implementation OS_object
COUNTED_BY_LIBDISPATCH
- (instancetype)init {
  _objc_fatal("-init called directly on %s", object_getClassName(self));
}
@end

CLASS(OS_dispatch_object, OS_object)
@implementation OS_dispatch_object
- (id)debugDescription {
  return debug_description(self);
}
- (void)dealloc {
  _objc_fatal("-dealloc called on a dispatch object (%s)", object_getClassName(self));
}
@end

CLASS(OS_dispatch_queue, OS_dispatch_object, <OS_dispatch_queue>)
@implementation OS_dispatch_queue
- (id)description {
  const char* label = OS->queue_label(self);
  return string_with("<%s: %s>", object_getClassName(self), label ? label : "");
}
@end

#define PLAIN_CLASS(name, super, ...) \
  CLASS(name, super, __VA_ARGS__) \
  @implementation name \
  @end

PLAIN_CLASS(OS_dispatch_queue_serial_executor, OS_dispatch_queue)
PLAIN_CLASS(OS_dispatch_queue_serial, OS_dispatch_queue_serial_executor)
PLAIN_CLASS(OS_dispatch_queue_main, OS_dispatch_queue_serial)
PLAIN_CLASS(OS_dispatch_queue_mgr, OS_dispatch_queue_serial)
PLAIN_CLASS(OS_dispatch_queue_runloop, OS_dispatch_queue_serial)
PLAIN_CLASS(OS_dispatch_queue_concurrent, OS_dispatch_queue)
PLAIN_CLASS(OS_dispatch_queue_global, OS_dispatch_queue)
PLAIN_CLASS(OS_dispatch_workloop, OS_dispatch_queue_serial_executor)
PLAIN_CLASS(OS_dispatch_queue_attr, OS_dispatch_object, <OS_dispatch_queue_attr>)
PLAIN_CLASS(OS_dispatch_semaphore, OS_dispatch_object, <OS_dispatch_semaphore>)
PLAIN_CLASS(OS_dispatch_group, OS_dispatch_object, <OS_dispatch_group>)
PLAIN_CLASS(OS_dispatch_source, OS_dispatch_object, <OS_dispatch_source>)
PLAIN_CLASS(OS_dispatch_io, OS_dispatch_object, <OS_dispatch_io>)
PLAIN_CLASS(OS_dispatch_operation, OS_dispatch_object)
PLAIN_CLASS(OS_dispatch_disk, OS_dispatch_object)

// Foundation makes NSData the superclass (NSPlatformInitialize), which gets everything from -length and -bytes.
CLASS(OS_dispatch_data, NSObject, <OS_dispatch_data>)
@implementation OS_dispatch_data
COUNTED_BY_LIBDISPATCH
- (id)debugDescription {
  return debug_description(self);
}
- (NSUInteger)length {
  return OS->data_size(self);
}
- (const void*)bytes {
  return OS->data_bytes(self);
}
@end
PLAIN_CLASS(OS_dispatch_data_empty, OS_dispatch_data)

PLAIN_CLASS(OS_os_log, OS_object)
PLAIN_CLASS(OS_xpc_object, OS_object)
PLAIN_CLASS(OS_xpc_dictionary, OS_xpc_object)
PLAIN_CLASS(OS_xpc_error, OS_xpc_object)
