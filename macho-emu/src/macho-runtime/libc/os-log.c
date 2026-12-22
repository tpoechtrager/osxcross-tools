/* os_log and asl_log. On macOS the messages go to the unified system log, which a program does not see on its
   stdout or stderr (AddressSanitizer writes every line of a report to both stderr and the system log). Here they are
   dropped. os_log_type_enabled answers as macOS 26 does without a logging profile: debug messages are off. */
#include <stdarg.h>
#include <stdint.h>

char os_log_default[64] __asm__("__os_log_default");
char os_log_disabled[64] __asm__("__os_log_disabled");

/* The plain message of libsystem_trace's os_log_simple: dropped as the others. */
void _os_log_simple(uint8_t type, const char* subsystem, const char* message) {
  (void)type;
  (void)subsystem;
  (void)message;
}

_Bool os_log_type_enabled(void* log, uint8_t type) {
  return log != (void*)os_log_disabled && type != 2; /* OS_LOG_TYPE_DEBUG */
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

int asl_vlog(void* client, void* msg, int level, const char* format, va_list ap) {
  (void)client;
  (void)msg;
  (void)level;
  (void)format;
  (void)ap;
  return 0;
}

int asl_log(void* client, void* msg, int level, const char* format, ...) {
  (void)client;
  (void)msg;
  (void)level;
  (void)format;
  return 0;
}

/* The calls that the os_log macros of older SDKs (iOS 11) use. */
void* _os_log_create(void* dso, const char* subsystem, const char* category) {
  static char log[16];

  (void)dso;
  (void)subsystem;
  (void)category;
  return log;
}

void _os_log_internal(void* dso, void* log, uint8_t type, const char* message, ...) {
  (void)dso;
  (void)log;
  (void)type;
  (void)message;
}
