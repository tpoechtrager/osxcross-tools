/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The checks of libsandbox: the program runs without a sandbox, so every operation is allowed (0).
   SANDBOX_CHECK_NO_REPORT is the flag of the filter type that macOS 26 exports (0x40000000). */
#include <sys/types.h>

const int SANDBOX_CHECK_NO_REPORT = 0x40000000;

int sandbox_check(pid_t pid, const char* operation, int type, ...) {
  (void)pid;
  (void)operation;
  (void)type;
  return 0;
}
