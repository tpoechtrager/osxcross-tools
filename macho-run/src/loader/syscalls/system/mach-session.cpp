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

// The directory of a run for Mach IPC between its processes
// (macho-runtime/libc/mach/mach-ipc.c): each process that uses it has a socket
// there, and the bootstrap names are files. The first macho-run of a run picks
// the directory, creates nothing, and passes its path to the macho-run of its
// children in MACHO_RUN_MACH_SESSION. The directory name ends with the pid of
// that first macho-run, which removes it when it ends (also after exec, which
// keeps the pid).
#include "core/machine.h"
#include "support/own-descriptors.h"
#include "syscalls/system/mach-session.h"
#include "syscalls/syscalls.h"
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <string>
#include <sys/un.h>
#include <unistd.h>

static std::string sessionDir;

const std::string &machSessionDir() {
  if (!sessionDir.empty())
    return sessionDir;

  const char *inherited = getenv("MACHO_RUN_MACH_SESSION");

  if (inherited && *inherited) {
    sessionDir = inherited;
    return sessionDir;
  }

  // The sockets "p<pid>" must fit into sun_path: 104 bytes on Darwin, where the
  // guest builds the address.
  const char *tmp = getenv("TMPDIR");
  std::string dir = std::string(tmp && *tmp ? tmp : "/tmp") +
                    "/macho-run-mach-" + std::to_string(getpid());

  if (dir.size() + 12 > 100)
    dir = "/tmp/macho-run-mach-" + std::to_string(getpid());

  sessionDir = dir;
  return sessionDir;
}

bool ownsMachSession() {
  const std::string &dir = machSessionDir();
  std::string suffix = "-" + std::to_string(getpid());
  return dir.size() >= suffix.size() &&
         dir.compare(dir.size() - suffix.size(), suffix.size(), suffix) == 0;
}

void machSessionCleanup() {
  if (sessionDir.empty() || !ownsMachSession())
    return;

  LoaderFdLimit raised;
  DIR *d = opendir(sessionDir.c_str());

  if (!d)
    return;

  while (struct dirent *e = readdir(d))
    if (strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0)
      unlink((sessionDir + "/" + e->d_name).c_str());

  closedir(d);
  rmdir(sessionDir.c_str());
}

// Call::MACH_SESSION(buf, size): the path of the directory, without a
// terminating 0. Returns its length or -errno.
void Syscalls::sysMachSession(uint64_t buf, uint64_t size) {
  const std::string &dir = machSessionDir();

  if (dir.size() > size) {
    machine.setRet(-ERANGE);
    return;
  }

  machine.setRet(machine.mem().store(buf, dir.data(), dir.size())
                     ? (int64_t)dir.size()
                     : -EFAULT);
}
