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

#include "common/tests/harness/script-server.h"

#include <csignal>

#include <sys/wait.h>
#include <unistd.h>

#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

ScriptServer::ScriptServer(const std::string &script,
                           const std::vector<std::string> &args,
                           const std::string &dir)
    : pid(-1) {
  const std::string python = requirePython();
  std::vector<const char *> command = {python.c_str(), "-I", script.c_str()};

  for (const std::string &arg : args)
    command.push_back(arg.c_str());

  command.push_back(nullptr);
  unlink((dir + "/port").c_str());
  pid = fork();
  REQUIRE(pid >= 0);

  if (pid == 0) {
    const char *const env[] = {"PATH=/usr/bin:/bin", nullptr};
    execve(python.c_str(), const_cast<char *const *>(command.data()),
           const_cast<char *const *>(env));
    _exit(127);
  }

  for (int i = 0; i < 500 && port.empty(); ++i) {
    usleep(20000);
    std::string text;
    ut::readFile(dir + "/port", text);
    // Without the line end, it is not complete yet.
    port = text.substr(0, text.find('\n') + 1);
  }

  if (port.empty()) {
    // The destructor does not run after this.
    kill(pid, SIGKILL);
    waitpid(pid, nullptr, 0);
    FAIL(script + " did not start");
  }

  port.resize(port.size() - 1);
}

ScriptServer::~ScriptServer() {
  kill(pid, SIGKILL);
  waitpid(pid, nullptr, 0);
}

} // namespace harness
