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

#include "sdk/path.h"

#include <vector>

namespace sdk {

namespace {

bool endsWith(const std::string &text, const std::string &suffix) {
  return text.size() >= suffix.size() &&
         text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// Splits at '/' into at most 'limit' parts; the last part keeps the rest.
std::vector<std::string> split(const std::string &path, size_t limit) {
  std::vector<std::string> parts;
  size_t start = 0;

  while (parts.size() + 1 < limit) {
    size_t slash = path.find('/', start);

    if (slash == std::string::npos)
      break;

    parts.push_back(path.substr(start, slash - start));
    start = slash + 1;
  }

  parts.push_back(path.substr(start));
  return parts;
}

} // unnamed namespace

bool isAppName(const std::string &name) {
  return name.size() >= 9 && name.compare(0, 5, "Xcode") == 0 &&
         endsWith(name, ".app") && name.find('/') == std::string::npos;
}

std::string stripDotSlash(const std::string &path) {
  if (path == ".")
    return std::string();

  if (path.compare(0, 2, "./") == 0)
    return path.substr(2);

  return path;
}

Location classify(const std::string &fullPath) {
  Location location;
  const std::string path = stripDotSlash(fullPath);
  // app, Contents, Developer, Platforms|Toolchains, X, ...
  std::vector<std::string> p = split(path, 5);

  if (p.size() < 5 || !isAppName(p[0]) || p[1] != "Contents" ||
      p[2] != "Developer")
    return location;

  if (p[3] == "Toolchains") {
    // p[4] is "XcodeDefault.xctoolchain" or "XcodeDefault.xctoolchain/...".
    const std::string xctoolchain = "XcodeDefault.xctoolchain";

    if (p[4] == xctoolchain) {
      location.kind = Location::TOOLCHAIN;
    } else if (p[4].compare(0, xctoolchain.size() + 1, xctoolchain + "/") ==
               0) {
      location.kind = Location::TOOLCHAIN;
      location.rest = p[4].substr(xctoolchain.size() + 1);
    }

    location.app = p[0];
    return location;
  }

  if (p[3] != "Platforms")
    return location;

  // Platforms/<name>.platform/Developer/SDKs/<sdk>/<rest>
  std::vector<std::string> q = split(p[4], 4);

  if (q.size() < 4 || !endsWith(q[0], ".platform") ||
      q[0].size() <= 9 || q[1] != "Developer" || q[2] != "SDKs")
    return location;

  location.kind = Location::SDK_ENTRY;
  location.app = p[0];
  location.platform = q[0].substr(0, q[0].size() - 9);

  // q[3] is "<sdk>" or "<sdk>/<rest>".
  std::vector<std::string> r = split(q[3], 2);
  location.sdk = r[0];

  if (r.size() > 1)
    location.rest = r[1];

  return location;
}

bool mayContainSdk(const std::string &fullPath) {
  const std::string path = stripDotSlash(fullPath);

  if (path.empty())
    return true;

  const std::vector<std::string> p = split(path, 5);

  // The installer packages of old images: the files of the directory.
  if (p.size() == 1 && p[0] == "Packages")
    return true;

  if (!isAppName(p[0]))
    return false;

  if (p.size() == 1)
    return true;

  if (p[1] != "Contents")
    return false;

  if (p.size() == 2)
    return true;

  if (p[2] != "Developer")
    return false;

  if (p.size() == 3)
    return true;

  if (p[3] != "Platforms" && p[3] != "Toolchains")
    return false;

  if (p.size() == 4)
    return true;

  // Platforms/<name>.platform[/Developer[/SDKs[/...]]]
  if (p[3] == "Platforms") {
    const std::vector<std::string> q = split(p[4], 4);

    if (!endsWith(q[0], ".platform") || q[0].size() <= 9)
      return false;

    if (q.size() == 1)
      return true;

    if (q[1] != "Developer")
      return false;

    if (q.size() == 2)
      return true;

    return q[2] == "SDKs";
  }

  // Toolchains/XcodeDefault.xctoolchain[/usr[/include[/c++...]]]
  const std::string xctoolchain = "XcodeDefault.xctoolchain";
  const std::vector<std::string> q = split(p[4], 2);

  if (q[0] != xctoolchain)
    return false;

  if (q.size() == 1)
    return true;

  // What is kept is below usr/include/c++/v1, usr/lib/c++/v1 and
  // usr/share/man (see index.cpp): the directories on the way, and all that
  // is below them.
  const std::string &rest = q[1];
  static const char *const Roots[] = {"usr/include/c++/v1", "usr/lib/c++/v1",
                                      "usr/share/man"};

  for (size_t i = 0; i < 3; i++) {
    const std::string root = Roots[i];

    // A directory on the way to the root or inside it.
    if (rest.size() <= root.size() ? root.compare(0, rest.size(), rest) == 0 &&
                                         (rest.size() == root.size() ||
                                          root[rest.size()] == '/')
                                   : rest.compare(0, root.size() + 1,
                                                  root + "/") == 0)
      return true;
  }

  return false;
}

} // namespace sdk
