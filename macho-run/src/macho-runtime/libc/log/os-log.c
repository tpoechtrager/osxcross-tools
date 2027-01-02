/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* os_log. On macOS the messages go to the unified system log, which a program does not see on its
   stdout or stderr (AddressSanitizer writes every line of a report to both stderr and the system log). Here they are
   dropped. os_log_type_enabled answers as macOS 26 does without a logging profile: debug messages are off. */
#include <mrun-objc.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

/* A handle is an Objective-C object that is never freed, as on macOS: with ARC the compiler retains and releases it. */
void* mrun_class_os_log[5] = {0};
struct os_log {
  struct mrun_os_object head;
  char unused[48];
};
struct os_log os_log_default __asm__("__os_log_default") = {MRUN_OS_OBJECT_STATIC(mrun_class_os_log), {0}};
struct os_log os_log_disabled __asm__("__os_log_disabled") = {MRUN_OS_OBJECT_STATIC(mrun_class_os_log), {0}};

void* os_log_create(const char* subsystem, const char* category) {
  static struct os_log log = {MRUN_OS_OBJECT_STATIC(mrun_class_os_log), {0}};

  (void)subsystem;
  (void)category;
  return &log;
}

/* The plain message of libsystem_trace's os_log_simple: dropped as the others. */
void _os_log_simple(uint8_t type, const char* subsystem, const char* message) {
  (void)type;
  (void)subsystem;
  (void)message;
}

_Bool os_log_type_enabled(void* log, uint8_t type) {
  return log != (void*)&os_log_disabled && type != 2; /* OS_LOG_TYPE_DEBUG */
}

void _os_log_impl(void* dso, void* log, uint8_t type, const char* format, uint8_t* buf, uint32_t size) {
  (void)dso;
  (void)log;
  (void)type;
  (void)format;
  (void)buf;
  (void)size;
}

void _os_log_error_impl(void* dso, void* log, uint8_t type, const char* format, uint8_t* buf, uint32_t size) {
  _os_log_impl(dso, log, type, format, buf, size);
}

void _os_log_fault_impl(void* dso, void* log, uint8_t type, const char* format, uint8_t* buf, uint32_t size) {
  _os_log_impl(dso, log, type, format, buf, size);
}

void _os_log_debug_impl(void* dso, void* log, uint8_t type, const char* format, uint8_t* buf, uint32_t size) {
  _os_log_impl(dso, log, type, format, buf, size);
}

/* The os_trace macros of <os/trace.h>. The sanitizer runtimes of some LLVM versions (16, 19, 20) import it. */
void _os_trace_with_buffer(void* dso, const char* message, uint8_t type, const void* buffer, size_t size,
                           void* payload) {
  (void)dso;
  (void)message;
  (void)type;
  (void)buffer;
  (void)size;
  (void)payload;
}

/* os_trace_info and os_trace_debug ask these first. The answers are those of macOS 27.3 for a command line program. */
_Bool os_trace_info_enabled(void) {
  return 1;
}

_Bool os_trace_debug_enabled(void) {
  return 0;
}

/* The calls that the os_log macros of older SDKs (iOS 11) use. */
void* _os_log_create(void* dso, const char* subsystem, const char* category) {
  (void)dso;
  return os_log_create(subsystem, category);
}

void _os_log_internal(void* dso, void* log, uint8_t type, const char* message, ...) {
  (void)dso;
  (void)log;
  (void)type;
  (void)message;
}
