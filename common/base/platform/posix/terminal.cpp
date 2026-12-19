/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/base/platform/platform.h"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <termios.h>
#include <unistd.h>

namespace platform {

namespace {

// The settings to restore if a signal ends the program during the prompt.
struct termios savedSettings;

extern "C" void restoreTerminalAndRaise(int signalNumber) {
  tcsetattr(STDIN_FILENO, TCSANOW, &savedSettings);
  signal(signalNumber, SIG_DFL);
  raise(signalNumber);
}

} // unnamed namespace

bool isTerminal(int stream) { return isatty(stream); }

bool enableAnsiSequences(int stream) {
  if (!isTerminal(stream))
    return false;

  const char *term = getenv("TERM");
  return term != nullptr && *term != '\0' && strcmp(term, "dumb") != 0;
}

bool readPassword(const std::string &prompt, std::string &password) {
  if (!isTerminal(STDIN_FILENO) || !isTerminal(STDERR_FILENO) ||
      tcgetattr(STDIN_FILENO, &savedSettings) != 0)
    return false;

  // memset instead of "= {}": GCC 4.9 warns -Wmissing-field-initializers for
  // an empty initializer (GCC bug 61489).
  struct sigaction action, oldInterrupt, oldTerminate, oldHangUp;
  memset(&action, 0, sizeof(action));
  memset(&oldInterrupt, 0, sizeof(oldInterrupt));
  memset(&oldTerminate, 0, sizeof(oldTerminate));
  memset(&oldHangUp, 0, sizeof(oldHangUp));
  action.sa_handler = restoreTerminalAndRaise;
  sigemptyset(&action.sa_mask);
  sigaction(SIGINT, &action, &oldInterrupt);
  sigaction(SIGTERM, &action, &oldTerminate);
  sigaction(SIGHUP, &action, &oldHangUp);

  struct termios silent = savedSettings;
  silent.c_lflag &= ~static_cast<tcflag_t>(ECHO);
  tcsetattr(STDIN_FILENO, TCSAFLUSH, &silent);
  fputs(prompt.c_str(), stderr);
  fflush(stderr);

  std::string line;
  bool complete = false;
  char c = 0;

  while (read(STDIN_FILENO, &c, 1) == 1) {
    if (c == '\n') {
      complete = true;
      break;
    }

    line += c;
  }

  tcsetattr(STDIN_FILENO, TCSANOW, &savedSettings);
  sigaction(SIGINT, &oldInterrupt, nullptr);
  sigaction(SIGTERM, &oldTerminate, nullptr);
  sigaction(SIGHUP, &oldHangUp, nullptr);
  fputs("\n", stderr);

  if (!line.empty() && line.back() == '\r')
    line.pop_back();

  if (!complete)
    return false;

  password = line;
  return true;
}

} // namespace platform
