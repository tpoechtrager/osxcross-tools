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

#include "../../../macho-runtime/include/mrun-sysinfo.h"
#include "support/own-descriptors.h"
#include "syscalls/files/device-numbers.h"
#include "syscalls/system/system-version.h"
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

const char *const SystemVersionPath =
    "/System/Library/CoreServices/SystemVersion.plist";

namespace {

unsigned versionText; // 0: the program is not one of macOS
int versionFd = -1;   // the descriptor of the loader
dev_t versionDevice;
ino_t versionInode;

std::string plist() {
  const unsigned major = versionText / 10000, minor = versionText / 100 % 100,
                 patch = versionText % 100;
  std::string version = std::to_string(major) + "." + std::to_string(minor);

  if (patch)
    version += "." + std::to_string(patch);

  const std::string build =
      versionText == MRUN_MACOS_VERSION
          ? MRUN_MACOS_BUILD
          : std::to_string(mrun_darwin_major_of_macos(versionText)) + "A0";
  std::string s = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                  "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
                  "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                  "<plist version=\"1.0\">\n<dict>\n";
  auto add = [&](const char *key, const std::string &value) {
    s += std::string("\t<key>") + key + "</key>\n\t<string>" + value +
         "</string>\n";
  };

  add("ProductBuildVersion", build);
  add("ProductName", major >= 11 ? "macOS" : "Mac OS X");
  add("ProductUserVisibleVersion", version);
  add("ProductVersion", version);

  if (major >= 26) // from 26 on, iOS has the number of macOS
    add("iOSSupportVersion", version);

  return s + "</dict>\n</plist>\n";
}

// A read-only descriptor of a new file in memory with the text, or -errno.
int newFile() {
  const std::string text = plist();
#ifdef __linux__
  int fd = memfd_create("SystemVersion.plist", MFD_CLOEXEC);
#else
  const char *tmp = getenv("TMPDIR");
  std::string name =
      std::string(tmp && *tmp ? tmp : "/tmp") + "/macho-run-version-XXXXXX";
  int fd = mkstemp(&name[0]);
#endif

  if (fd < 0)
    return -errno;

  // 2025-06-05, so that the times do not change from run to run.
  const struct timespec times[2] = {{1749081600, 0}, {1749081600, 0}};
  bool ok = write(fd, text.data(), text.size()) == (ssize_t)text.size() &&
            fchmod(fd, 0444) == 0 && futimens(fd, times) == 0;
#ifndef __linux__
  int reading = ok ? open(name.c_str(), O_RDONLY | O_CLOEXEC) : -1;
  ok = reading >= 0;
  unlink(name.c_str());
  close(fd);
  fd = reading;
#endif

  if (!ok) {
    int e = errno;

    if (fd >= 0)
      close(fd);

    return -e;
  }

  return fd;
}

} // namespace

void provideSystemVersion(unsigned version) { versionText = version; }

bool isSystemVersionPath(const char *path, bool *slash) {
  if (!versionText || !path || path[0] != '/')
    return false;

  // Repeated slashes, "." and "..".
  std::string normal;
  const char *p = path;
  bool trailing = false;

  while (*p) {
    p += strspn(p, "/");
    size_t n = strcspn(p, "/");
    std::string part(p, n);
    p += n;

    if (part == "..") {
      size_t at = normal.rfind('/');
      normal.resize(at == std::string::npos ? 0 : at);
    } else if (!part.empty() && part != ".") {
      normal += "/" + part;
    }

    trailing = *p == '/' && p[strspn(p, "/")] == 0;

    if (trailing)
      break;
  }

  if (slash)
    *slash = trailing;

  return normal == SystemVersionPath;
}

int systemVersionDescriptor() {
  if (versionFd < 0) {
    LoaderFdLimit raised;
    int fd = newFile();

    if (fd < 0)
      return fd;

    struct stat st;
    versionFd = loaderFd(fd);

    if (versionFd < 0 || fstat(versionFd, &st) < 0)
      return -errno;

    versionDevice = st.st_dev;
    versionInode = st.st_ino;
  }

  return versionFd;
}

int openSystemVersion(int hostFlags) {
  if ((hostFlags & (O_CREAT | O_EXCL)) == (O_CREAT | O_EXCL))
    return -EEXIST;

  if ((hostFlags & O_ACCMODE) != O_RDONLY || (hostFlags & O_TRUNC))
    return -EPERM;

  if (hostFlags & O_DIRECTORY)
    return -ENOTDIR;

#ifdef __linux__
  int cached = systemVersionDescriptor();

  if (cached < 0)
    return cached;

  // The same file, with an offset of its own.
  int fd = open(("/proc/self/fd/" + std::to_string(cached)).c_str(),
                O_RDONLY | O_CLOEXEC | (hostFlags & O_NONBLOCK));
  return fd < 0 ? -errno : fd;
#else
  return newFile();
#endif
}

int accessSystemVersion(int mode) {
  return (mode & W_OK) ? EPERM : (mode & X_OK) ? EACCES : 0;
}

void ownSystemVersion(int64_t *v) {
  if (versionFd >= 0 && v[0] == darwinDevice(versionDevice) &&
      v[1] == (int64_t)versionInode) {
    v[2] = S_IFREG | 0444; // mode
    v[3] = 1;              // links
    v[4] = v[5] = 0;       // root:wheel
  }
}
