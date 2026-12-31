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

#include "path.h"
#include "support/own-descriptors.h"
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <fcntl.h>
#include <vector>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <climits>
#endif
#ifdef __FreeBSD__
#include <sys/types.h>
#include <sys/sysctl.h>
#endif

// On macOS /etc, /tmp and /var are links into /private, and programs have paths
// such as /private/etc/ssl/cert.pem built in.
std::string hostPath(const std::string &path) {
  static const std::string Prefix = "/private";
  static const bool HostHasPrivate = access(Prefix.c_str(), F_OK) == 0;
  std::string p = path;

  if (!HostHasPrivate) {
    for (const char *dir : {"/etc", "/tmp", "/var"}) {
      const std::string d = Prefix + dir;

      if (p.compare(0, d.size(), d) == 0 &&
          (p.size() == d.size() || p[d.size()] == '/')) {
        p.erase(0, Prefix.size());
        break;
      }
    }
  }

  return p;
}

const char *const FrameworksPath = "/System/Library/Frameworks";
static std::string frameworksDir;

void provideFrameworksDirectory(const std::string &dir) {
  if (access(FrameworksPath, F_OK) != 0 && access(dir.c_str(), F_OK) == 0)
    frameworksDir = dir;
}

bool isFrameworksPath(const std::string &path) {
  return !frameworksDir.empty() && path[0] == '/' &&
         path.find("Frameworks") != std::string::npos &&
         abspath(path) == FrameworksPath;
}

std::string hostPathToRead(const std::string &path) {
  if (isFrameworksPath(path))
    return frameworksDir;

  if (path == "/etc/ssl/cert.pem" && access(path.c_str(), F_OK) != 0) {
    for (const char *file : {"/etc/ssl/certs/ca-certificates.crt",
                             "/etc/pki/tls/certs/ca-bundle.crt"}) {
      if (access(file, F_OK) == 0)
        return file;
    }
  }

  return path;
}

std::string joinPath(const std::string &a, const std::string &b) {
  if (!b.empty() && b[0] == '/')
    return b;

  if (a.empty() || a.back() == '/')
    return a + b;

  return a + "/" + b;
}

std::string dirnameOf(const std::string &p) {
  size_t i = p.rfind('/');

  if (i == std::string::npos)
    return "";

  std::string d = p.substr(0, i + 1);

  while (d.size() > 1 && d.back() == '/')
    d.pop_back(); // like os.path.dirname: keep the root

  return d;
}

std::string selfExePath() {
#ifdef __APPLE__
  char buf[PATH_MAX], real[PATH_MAX];
  uint32_t size = sizeof buf;

  if (_NSGetExecutablePath(buf, &size) != 0 || !realpath(buf, real))
    return "";

  return real;
#elif defined(KERN_PROC_PATHNAME) // FreeBSD mounts no /proc
  const int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PATHNAME, -1};
  char self[4096];
  size_t size = sizeof self;
  return sysctl(mib, 4, self, &size, nullptr, 0) == 0 ? std::string(self)
                                                      : std::string();
#else
  char self[4096];
  ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
  return n > 0 ? std::string(self, n) : std::string();
#endif
}

std::string realPath(const std::string &p) {
  char buf[PATH_MAX];
  return realpath(p.c_str(), buf) ? std::string(buf) : abspath(p);
}

std::string abspath(const std::string &p) {
  std::string full = p;

  if (p.empty() || p[0] != '/') {
    char buf[4096];
    full = joinPath(getcwd(buf, sizeof buf) ? buf : "/", p);
  }

  std::vector<std::string> parts;
  size_t i = 0;

  while (i <= full.size()) {
    size_t j = full.find('/', i);

    if (j == std::string::npos)
      j = full.size();

    std::string c = full.substr(i, j - i);
    if (c == "..") {
      if (!parts.empty())
        parts.pop_back();
    } else if (!c.empty() && c != ".") {
      parts.push_back(c);
    }

    i = j + 1;
  }

  std::string r;

  for (auto &c : parts)
    r += "/" + c;

  return r.empty() ? "/" : r;
}

// Mach-O files, thin or universal, in either byte order.
bool isMachO(const std::string &path) {
  uint8_t m[4];
  LoaderFdLimit raised;
  int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);

  if (fd < 0)
    return false;

  ssize_t n = read(fd, m, 4);
  close(fd);

  if (n != 4)
    return false;

  uint32_t v =
      (uint32_t)m[0] << 24 | (uint32_t)m[1] << 16 | (uint32_t)m[2] << 8 | m[3];
  return v == 0xfeedfaceu || v == 0xfeedfacfu || v == 0xcefaedfeu ||
         v == 0xcffaedfeu || v == 0xcafebabeu || v == 0xcafebabfu ||
         v == 0xbebafecau || v == 0xbfbafecau;
}

// The words of the #! line of PATH, split as Darwin splits them: at blanks, up
// to a '#'.
bool shebangWords(const std::string &path, std::vector<std::string> &words) {
  char line[512];
  LoaderFdLimit raised;
  int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);

  if (fd < 0)
    return false;

  ssize_t n = read(fd, line, sizeof line);
  close(fd);

  if (n < 2 || line[0] != '#' || line[1] != '!')
    return false;

  words.clear();
  std::string word;

  for (ssize_t i = 2; i < n; i++) {
    const char c = line[i];
    const bool end = c == '\n' || c == '#';

    if (end || c == ' ' || c == '\t') {
      if (!word.empty()) {
        words.push_back(word);
        word.clear();
      }

      if (end)
        return !words.empty();
    } else {
      word += c;
    }
  }

  return false; // no end within the first 512 bytes
}
