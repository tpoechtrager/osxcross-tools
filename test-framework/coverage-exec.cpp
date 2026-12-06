/***********************************************************************
 *  OSXCross tools test framework                                      *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see test-framework/COPYING.                 *
 ***********************************************************************/

// Linked with COVERAGE=1 (-Wl,--wrap=execvp -Wl,--wrap=raise). A program that
// replaces itself with execvp(), or that ends by the signal that it raises
// itself, does not run the code that writes its coverage data. This writes
// the data before the exec and before the signal.

#include <unistd.h>

// The names are given by the profile runtime and by ld --wrap.
// NOLINTBEGIN(readability-identifier-naming)
extern "C" {
int __llvm_profile_write_file(void);
int __real_execvp(const char *file, char *const argv[]);
int __real_raise(int sig);

int __wrap_execvp(const char *file, char *const argv[]) {
  __llvm_profile_write_file();
  return __real_execvp(file, argv);
}

int __wrap_raise(int sig) {
  __llvm_profile_write_file();
  return __real_raise(sig);
}
}
// NOLINTEND(readability-identifier-naming)
