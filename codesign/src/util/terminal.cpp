/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "util/terminal.h"

#include <csignal>
#include <cstdio>

#include <termios.h>
#include <unistd.h>

namespace util {

namespace {

// The settings to restore if a signal ends the program during the prompt.
struct termios savedSettings;

extern "C" void restoreAndRaise(int signalNumber) {
  tcsetattr(STDIN_FILENO, TCSANOW, &savedSettings);
  signal(signalNumber, SIG_DFL);
  raise(signalNumber);
}

} // unnamed namespace

bool isInteractive() {
  return isatty(STDIN_FILENO) && isatty(STDERR_FILENO);
}

bool readPassword(const std::string &prompt, std::string &password) {
  if (!isInteractive() || tcgetattr(STDIN_FILENO, &savedSettings) != 0)
    return false;

  struct sigaction action = {};
  struct sigaction oldInterrupt = {}, oldTerminate = {}, oldHangUp = {};
  action.sa_handler = restoreAndRaise;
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

} // namespace util
