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

#include "common/base/platform/process.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace platform {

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

bool startProcess(const std::vector<std::string> &args, const std::string &dir,
                  const std::vector<std::string> &env, Process &process,
                  std::string &error) {
  process = Process();

  if (args.empty()) {
    error = "no program to run";
    return false;
  }

  int pipeFDs[2];
  int errorFDs[2];

  if (pipe(pipeFDs) != 0) {
    error = strerror(errno);
    return false;
  }

  if (pipe(errorFDs) != 0) {
    error = strerror(errno);
    close(pipeFDs[0]);
    close(pipeFDs[1]);
    return false;
  }

  // The pipes of other processes must not stay open in this one, or their
  // output would never end.
  fcntl(pipeFDs[0], F_SETFD, FD_CLOEXEC);
  fcntl(errorFDs[0], F_SETFD, FD_CLOEXEC);
  fcntl(errorFDs[1], F_SETFD, FD_CLOEXEC);

  std::vector<char *> argv;

  for (const std::string &arg : args)
    argv.push_back(const_cast<char *>(arg.c_str()));

  argv.push_back(nullptr);

  const pid_t pid = fork();

  if (pid < 0) {
    error = strerror(errno);
    for (int fd : {pipeFDs[0], pipeFDs[1], errorFDs[0], errorFDs[1]})
      close(fd);
    return false;
  }

  if (pid == 0) {
    // The child reports which call failed (0 chdir, 1 exec) and errno.
    int report[2] = {0, 0};
    const int devNull = open("/dev/null", O_RDONLY);

    if (devNull >= 0)
      dup2(devNull, STDIN_FILENO);

    dup2(pipeFDs[1], STDOUT_FILENO);
    dup2(pipeFDs[1], STDERR_FILENO);
    close(pipeFDs[1]);

    for (const std::string &entry : env) {
      const size_t equals = entry.find('=');

      if (equals != std::string::npos)
        setenv(entry.substr(0, equals).c_str(),
               entry.c_str() + equals + 1, 1);
      else
        unsetenv(entry.c_str());
    }

    if (!dir.empty() && chdir(dir.c_str()) != 0) {
      report[1] = errno;
    } else {
      execvp(argv[0], argv.data());
      report[0] = 1;
      report[1] = errno;
    }

    ssize_t ignored = write(errorFDs[1], report, sizeof(report));
    (void)ignored;
    _exit(127);
  }

  close(pipeFDs[1]);
  close(errorFDs[1]);

  int report[2] = {0, 0};
  ssize_t count;

  while ((count = read(errorFDs[0], report, sizeof(report))) < 0 &&
         errno == EINTR) {
  }

  close(errorFDs[0]);

  if (count == static_cast<ssize_t>(sizeof(report))) {
    error = (report[0] ? "cannot run " + args[0] : "cannot enter " + dir) +
            ": " + strerror(report[1]);
    close(pipeFDs[0]);

    while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
    }

    return false;
  }

  process.pid = pid;
  process.outputFD = pipeFDs[0];
  return true;
}

size_t waitForAny(const std::vector<Process *> &running) {
  for (;;) {
    std::vector<pollfd> fds(running.size());

    for (size_t i = 0; i < running.size(); ++i) {
      fds[i].fd = running[i]->outputFD;
      fds[i].events = POLLIN;
      fds[i].revents = 0;
    }

    if (poll(fds.data(), fds.size(), -1) < 0 && errno != EINTR) {
      // Without poll, the output of the first process is read to its end.
      fds.assign(fds.size(), pollfd());
      fds[0].revents = POLLIN;
    }

    for (size_t i = 0; i < running.size(); ++i) {
      if (!fds[i].revents)
        continue;

      Process &process = *running[i];
      char buffer[4096];
      const ssize_t count = read(process.outputFD, buffer, sizeof(buffer));

      if (count > 0) {
        process.output.append(buffer, static_cast<size_t>(count));
        continue;
      }

      if (count < 0 && errno == EINTR)
        continue;

      // The end of the output: the process has ended or is about to.
      close(process.outputFD);
      process.outputFD = -1;
      int status = 0;

      while (waitpid(process.pid, &status, 0) < 0 && errno == EINTR) {
      }

      process.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
      return i;
    }
  }
}

void replaceProcess(const std::string &path,
                    const std::vector<std::string> &args, std::string &error) {
  std::vector<char *> argv;

  for (const std::string &arg : args)
    argv.push_back(const_cast<char *>(arg.c_str()));

  argv.push_back(nullptr);
  execv(path.c_str(), argv.data());
  error = path + ": " + strerror(errno);
}

std::string getExecutablePath() {
#if defined(__linux__)
  return "/proc/self/exe";
#elif defined(__APPLE__)
  std::vector<char> path(4096);
  uint32_t size = static_cast<uint32_t>(path.size());

  if (_NSGetExecutablePath(path.data(), &size) == 0)
    return path.data();

  // It put the size that is needed into 'size'.
  path.resize(size);
  return _NSGetExecutablePath(path.data(), &size) == 0 ? path.data() : "";
#else
  return std::string();
#endif
}

} // namespace platform
