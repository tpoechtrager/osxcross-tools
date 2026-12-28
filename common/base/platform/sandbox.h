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


#ifndef OSXCROSS_COMMON_BASE_PLATFORM_SANDBOX_H
#define OSXCROSS_COMMON_BASE_PLATFORM_SANDBOX_H

// Running a program that is not trusted. POSIX only, and only Linux 5.12 and
// later on x86_64 and arm64 can do it: with a user, mount, PID, network, IPC
// and UTS namespace and a seccomp filter. The other systems, and those that
// forbid user namespaces, always fail; the program never runs without the
// sandbox.
//
// The program sees the system directories (/usr, /lib, ... and what the
// dynamic linker needs of /etc), the paths of the Sandbox and an empty /tmp of
// its own, and nothing else of the file system. It has no network, no other
// processes and no capabilities, and reaches only those Unix sockets of other
// programs that are in a visible directory. Its processes end with it. Its use
// of memory and processor time is not limited.

#include <string>
#include <vector>

namespace platform {

struct Sandbox {
  Sandbox() : descriptor(-1) {}

  // Files and directories, absolute. They must exist. A symbolic link is
  // resolved, and links inside of a directory only reach what is visible.
  std::vector<std::string> readOnly;
  std::vector<std::string> writable;
  // Directories that must not be visible, such as the home directory: it is
  // an error if a path above, or a system directory, is or contains one.
  std::vector<std::string> hidden;
  // The complete environment, as NAME=value.
  std::vector<std::string> environment;
  std::string dir; // the working directory; /tmp if empty
  // An open descriptor that the program gets besides standard output and
  // standard error, or -1. Standard input is /dev/null.
  int descriptor;
};

// Runs args[0], an absolute path, and waits for it. exitCode is its exit code,
// or 128 plus the signal that ended it. False with a message if it did not
// run. The caller must have only one thread.
bool runInSandbox(const std::vector<std::string> &args, const Sandbox &sandbox,
                  int &exitCode, std::string &error);

// Tries whether runInSandbox() works here. False with the reason.
bool isSandboxAvailable(std::string &error);

} // namespace platform

#endif // OSXCROSS_COMMON_BASE_PLATFORM_SANDBOX_H
