/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#include "util/process.h"

#include <cerrno>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace util {

bool captureOutput(const std::vector<std::string> &args, std::string &output,
                   int &exitCode) {
  output.clear();
  exitCode = -1;

  if (args.empty())
    return false;

  int pipeFDs[2];

  if (pipe(pipeFDs) != 0)
    return false;

  // A second pipe reports a failed exec to the parent: it is closed on exec
  // and receives errno otherwise.
  int errorFDs[2];

  if (pipe(errorFDs) != 0) {
    close(pipeFDs[0]);
    close(pipeFDs[1]);
    return false;
  }

  fcntl(errorFDs[1], F_SETFD, FD_CLOEXEC);

  std::vector<char *> argv;

  for (const std::string &arg : args)
    argv.push_back(const_cast<char *>(arg.c_str()));

  argv.push_back(nullptr);

  const pid_t pid = fork();

  if (pid < 0) {
    for (int fd : {pipeFDs[0], pipeFDs[1], errorFDs[0], errorFDs[1]})
      close(fd);
    return false;
  }

  if (pid == 0) {
    const int devNull = open("/dev/null", O_RDWR);

    if (devNull >= 0) {
      dup2(devNull, STDIN_FILENO);
      dup2(devNull, STDERR_FILENO);
    }

    dup2(pipeFDs[1], STDOUT_FILENO);
    close(pipeFDs[0]);
    close(pipeFDs[1]);
    close(errorFDs[0]);
    execvp(argv[0], argv.data());

    const int error = errno;
    ssize_t ignored = write(errorFDs[1], &error, sizeof(error));
    (void)ignored;
    _exit(127);
  }

  close(pipeFDs[1]);
  close(errorFDs[1]);

  char buffer[4096];
  ssize_t count;

  while ((count = read(pipeFDs[0], buffer, sizeof(buffer))) != 0) {
    if (count < 0) {
      if (errno == EINTR)
        continue;
      break;
    }

    output.append(buffer, static_cast<size_t>(count));
  }

  close(pipeFDs[0]);

  int execError = 0;
  const bool execFailed =
      read(errorFDs[0], &execError, sizeof(execError)) ==
      static_cast<ssize_t>(sizeof(execError));
  close(errorFDs[0]);

  int status = 0;

  while (waitpid(pid, &status, 0) < 0) {
    if (errno != EINTR)
      return false;
  }

  if (execFailed)
    return false;

  if (WIFEXITED(status))
    exitCode = WEXITSTATUS(status);

  return true;
}

} // namespace util
