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

#include <cerrno>
#include <csignal>
#include <string>
#include <vector>

#include <sys/wait.h>
#include <unistd.h>

#include "common/base/platform/lock.h"
#include "common/base/platform/platform.h"
#include "common/base/platform/process.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("one lock of a directory at a time") {
  const std::string dir = ut::tmpDir() + "/dir";
  const std::string link = ut::tmpDir() + "/link";
  REQUIRE(ut::makeDirs(dir));
  REQUIRE(ut::makeSymlink(dir, link));
  platform::DirectoryLock first;
  platform::DirectoryLock second;
  REQUIRE(first.lock(dir));
  errno = 0;
  CHECK(!second.lock(link));
  CHECK_EQ(errno, EWOULDBLOCK);
  first.unlock();
  CHECK(second.lock(link));
  CHECK(!first.lock(dir));
}

TEST("the lock of a directory that was removed") {
  const std::string dir = ut::tmpDir() + "/dir";
  REQUIRE(ut::makeDirs(dir));
  platform::DirectoryLock old;
  REQUIRE(old.lock(dir));
  REQUIRE(platform::removeDirectory(dir));
  platform::DirectoryLock lock;
  CHECK(!lock.lock(dir));
  CHECK_EQ(errno, ENOENT);
  REQUIRE(ut::makeDirs(dir));
  CHECK(lock.lock(dir));
}

TEST("only a directory can be locked") {
  const std::string file = ut::tmpDir() + "/file";
  REQUIRE(ut::writeFile(file, ""));
  platform::DirectoryLock lock;
  CHECK(!lock.lock(file));
  CHECK_EQ(errno, ENOTDIR);
}

TEST("the lock of a process that is killed") {
  const std::string dir = ut::tmpDir();
  int ready[2];
  REQUIRE(pipe(ready) == 0);
  const pid_t pid = fork();
  REQUIRE(pid >= 0);

  if (pid == 0) {
    platform::DirectoryLock lock;
    const char result = lock.lock(dir) ? '1' : '0';

    if (write(ready[1], &result, 1) == 1)
      pause();

    _exit(1);
  }

  char result = '0';
  CHECK_EQ(read(ready[0], &result, 1), 1);
  CHECK_EQ(result, '1');
  platform::DirectoryLock lock;
  CHECK(!lock.lock(dir));
  kill(pid, SIGKILL);
  waitpid(pid, nullptr, 0);
  CHECK(lock.lock(dir));
  close(ready[0]);
  close(ready[1]);
}

TEST("programs do not inherit the lock") {
  const std::string dir = ut::tmpDir() + "/dir";
  REQUIRE(ut::makeDirs(dir));
  platform::DirectoryLock first;
  REQUIRE(first.lock(dir));
  platform::Process process;
  std::string error;
  REQUIRE(platform::startProcess({"/bin/sh", "-c", "exec sleep 60"}, "", {},
                                 process, error));
  first.unlock();
  platform::DirectoryLock second;
  CHECK(second.lock(dir));
  kill(process.pid, SIGKILL);
  std::vector<platform::Process *> running = {&process};
  platform::waitForAny(running);
}
