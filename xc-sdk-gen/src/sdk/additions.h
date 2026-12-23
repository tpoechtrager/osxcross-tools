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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#ifndef XC_SDK_GEN_SDK_ADDITIONS_H
#define XC_SDK_GEN_SDK_ADDITIONS_H

// What gen_sdk_package.sh copies from the toolchain into an SDK: the libc++
// headers if the SDK has none (no usr/include/c++/v1/version), from
// usr/lib/c++/v1 (Xcode 5) or else usr/include/c++/v1, as
// usr/include/c++/v1; and for the macOS SDK the content of usr/share/man
// into usr/share/man. The files of the toolchain win over those that the SDK
// has under the same path. The script also makes usr/include/c++ in every SDK
// and usr/share/man in the macOS SDK; here usr/include/c++ is made only when
// libc++ headers are added (an empty directory is not part of what the SDK
// has), and usr/share/man if the toolchain has the man pages.

#include <cstdint>
#include <string>
#include <vector>

namespace sdk {

// An entry of the toolchain that may be copied into the SDKs. The path is
// relative to the toolchain directory.
struct ToolchainEntry {
  enum Type { FILE, DIRECTORY, SYMLINK };

  ToolchainEntry()
      : type(FILE), mode(0), uid(0), gid(0), mtime(0),
        linkWithoutData(false) {}

  Type type;
  std::string path;
  uint32_t mode;
  uint32_t uid;
  uint32_t gid;
  int64_t mtime;
  std::string link;           // SYMLINK: the target
  std::vector<uint8_t> data;  // FILE
  bool linkWithoutData; // a hard link whose data is in another record
};

struct Addition {
  Addition() : entry(nullptr) {}

  std::string target; // the path in the SDK
  const ToolchainEntry *entry;
};

struct Additions {
  // In the order of the paths of the toolchain, so that a directory comes
  // before what is in it.
  std::vector<Addition> items;
  // Directories that must exist in the SDK, as "mkdir -p" makes them (with
  // their parents).
  std::vector<std::string> directories;
};

// 'libcxx': the SDK has no libc++ headers of its own. 'man': it is the SDK
// of macOS.
Additions planAdditions(const std::vector<ToolchainEntry> &toolchain,
                        bool libcxx, bool man);

// The directories above a path ("a/b/c" gives "a", "a/b"), nearest to the
// root first.
std::vector<std::string> parentDirectories(const std::string &path);

} // namespace sdk

#endif // XC_SDK_GEN_SDK_ADDITIONS_H
