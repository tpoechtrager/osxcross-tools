/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#ifndef OSXCROSS_MACHO_RUN_SUPPORT_ERROR_H
#define OSXCROSS_MACHO_RUN_SUPPORT_ERROR_H

// The exit statuses of the loader, the exceptions that end a program run, and
// fmt().

#include <stdexcept>
#include <string>

// Reserved exit codes. A program that exits with one of these itself cannot be
// told apart.
enum ExitCode {
  EXIT_UNDEFINED = 111,
  EXIT_READ_FAULT = 112,
  EXIT_WRITE_FAULT = 113,
  EXIT_FETCH_FAULT = 114,
  EXIT_PROT_FAULT = 115,
  EXIT_ALIGN_FAULT = 116,
  EXIT_TIMEOUT = 117,
  EXIT_BAD_IMAGE = 118,
  EXIT_INTERNAL = 119,
  EXIT_BAD_SYSCALL = 120,
  EXIT_OTHER_EXCEPTION = 121,
  EXIT_DEADLOCK = 122,
  EXIT_ABORT = 134
};

// A failure of the program or of the loader: main() prints "macho-run:
// <message>" and exits with CODE.
struct Fail : std::runtime_error {
  int code;
  // the Darwin signal of a CPU fault, 0 when the code alone tells it
  // (Machine::exitWith)
  int sig;
  // more lines for the terminal, each with its newline; dlerror() has only
  // what()
  std::string details;

  Fail(int c, const std::string &m, int s = 0)
      : std::runtime_error(m), code(c), sig(s) {}
};

// An address of the program that it cannot read or write (Memory::mustRead and
// mustWrite). A file or socket call fails with EFAULT; elsewhere it ends the
// program as any other Fail.
struct ProgramAddressFault : Fail {
  using Fail::Fail;
};

// printf into a string.
std::string fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));

#endif // OSXCROSS_MACHO_RUN_SUPPORT_ERROR_H
