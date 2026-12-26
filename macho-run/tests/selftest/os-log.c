// os_log, asl_log and os_trace, as the sanitizer runtimes call them for a report: the messages go to the system log
// of macOS, not to stdout or stderr. The expected output, os-log.expected, is from macOS 26 (x86_64); the selftest
// also checks that stderr stays empty.
#include <asl.h>
#include <os/log.h>
#include <os/trace.h>
#include <stdio.h>

#pragma clang diagnostic ignored "-Wdeprecated-declarations"

int main(void) {
  os_log_t log = os_log_create("org.example.test", "selftest");

  printf("default log %d, created log %d\n", OS_LOG_DEFAULT != 0, log != 0);
  printf("enabled: default %d info %d debug %d error %d fault %d\n", os_log_type_enabled(OS_LOG_DEFAULT, OS_LOG_TYPE_DEFAULT),
         os_log_type_enabled(OS_LOG_DEFAULT, OS_LOG_TYPE_INFO), os_log_type_enabled(OS_LOG_DEFAULT, OS_LOG_TYPE_DEBUG),
         os_log_type_enabled(OS_LOG_DEFAULT, OS_LOG_TYPE_ERROR), os_log_type_enabled(OS_LOG_DEFAULT, OS_LOG_TYPE_FAULT));
  printf("os_trace enabled: info %d debug %d\n", os_trace_info_enabled(), os_trace_debug_enabled()); // macOS 27.3
  fflush(stdout);
  os_log(OS_LOG_DEFAULT, "default %d", 1);
  os_log_info(log, "info %s", "x");
  os_log_debug(log, "debug");
  os_log_error(OS_LOG_DEFAULT, "%{public}s", "error line");
  os_log_fault(log, "fault %p", (void*)log);
  os_trace("trace %d", 2); // _os_trace_with_buffer
  int info = 0, debug = 0;
  os_trace_info("trace %d", info = 1);
  os_trace_debug("trace %d", debug = 1);
  printf("os_trace evaluates arguments: info %d debug %d\n", info, debug);
  printf("asl_log %d\n", asl_log(NULL, NULL, ASL_LEVEL_ERR, "%s", "asl line"));
  return 0;
}
