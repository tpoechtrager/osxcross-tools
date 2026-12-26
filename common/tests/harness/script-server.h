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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_SCRIPT_SERVER_H
#define OSXCROSS_COMMON_TESTS_HARNESS_SCRIPT_SERVER_H

// A server for the tests that is written in Python and listens on 127.0.0.1.
// The test is skipped without python3.

#include <string>
#include <vector>

namespace harness {

class ScriptServer {
public:
  // Runs the script with the arguments while the object lives. The script
  // writes its port to <dir>/port when it is ready.
  ScriptServer(const std::string &script, const std::vector<std::string> &args,
               const std::string &dir);
  ~ScriptServer();
  ScriptServer(const ScriptServer &) = delete;
  ScriptServer &operator=(const ScriptServer &) = delete;

  const std::string &getPort() const { return port; }

private:
  std::string port;
  int pid;
};

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_SCRIPT_SERVER_H
