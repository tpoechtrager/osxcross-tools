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

#include <cstring>

#include "common/base/util/text.h"

namespace sdk {

namespace {

// A part of a path, without a copy. It points into the string that was
// split and is valid as long as that string is.
struct Piece {
  Piece() : data(nullptr), size(0) {}
  Piece(const char *data, size_t size) : data(data), size(size) {}

  bool is(const char *text) const {
    size_t length = strlen(text);
    return size == length && memcmp(data, text, length) == 0;
  }

  bool endsWith(const char *suffix) const {
    size_t length = strlen(suffix);
    return size >= length && memcmp(data + size - length, suffix, length) == 0;
  }

  std::string str() const { return std::string(data, size); }

  const char *data;
  size_t size;
};

// The path without a leading "./"; "." gives an empty piece.
Piece withoutDotSlash(const std::string &path) {
  if (path == ".")
    return Piece(path.data(), 0);

  if (path.compare(0, 2, "./") == 0)
    return Piece(path.data() + 2, path.size() - 2);

  return Piece(path.data(), path.size());
}

// Splits at '/' into at most 'limit' (at most 5) parts; the last part keeps
// the rest. Returns the number of parts.
size_t split(Piece path, size_t limit, Piece *parts) {
  size_t count = 0;

  while (count + 1 < limit) {
    const void *slash = path.size ? memchr(path.data, '/', path.size) : nullptr;

    if (!slash)
      break;

    size_t length = static_cast<const char *>(slash) - path.data;
    parts[count++] = Piece(path.data, length);
    path = Piece(path.data + length + 1, path.size - length - 1);
  }

  parts[count++] = path;
  return count;
}

// "Xcode*.app" without a slash.
bool isAppName(const Piece &name) {
  return name.size >= 9 && memcmp(name.data, "Xcode", 5) == 0 &&
         name.endsWith(".app") && !memchr(name.data, '/', name.size);
}

} // unnamed namespace

bool isAppName(const std::string &name) {
  return isAppName(Piece(name.data(), name.size()));
}

bool isSafeFileName(const std::string &name) {
  return !name.empty() && name != "." && name != ".." &&
         name.find_first_of(std::string("/\\:\0", 4)) == std::string::npos;
}

bool isSdkPackageName(const std::string &name) {
  return isSafeFileName(name) && name.size() > 10 &&
         util::startsWith(name, "MacOSX") &&
         name[6] >= '0' && name[6] <= '9' &&
         name.compare(name.size() - 4, 4, ".pkg") == 0 &&
         name.find("Patch") == std::string::npos;
}

bool isSdkPackageArchive(const std::string &path, std::string &name) {
  const std::string suffix = "/Contents/Archive.pax.gz";

  if (!util::startsWith(path, "Packages/") || !util::endsWith(path, suffix))
    return false;

  // Packages/<name>.pkg/..., or Packages/Packages/<name>.pkg/... (Xcode 2.5)
  std::string middle = path.substr(9, path.size() - 9 - suffix.size());

  if (util::startsWith(middle, "Packages/"))
    middle = middle.substr(9);

  if (middle.find('/') != std::string::npos || !isSdkPackageName(middle))
    return false;

  name = middle;
  return true;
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
  // app, Contents, Developer, Platforms|Toolchains, X, ...
  Piece p[5];
  size_t count = split(withoutDotSlash(fullPath), 5, p);

  if (count < 5 || !isAppName(p[0]) || !p[1].is("Contents") ||
      !p[2].is("Developer"))
    return location;

  if (p[3].is("Toolchains")) {
    // p[4] is "XcodeDefault.xctoolchain" or "XcodeDefault.xctoolchain/...".
    static const char Xctoolchain[] = "XcodeDefault.xctoolchain";
    const size_t length = sizeof(Xctoolchain) - 1;

    if (p[4].is(Xctoolchain)) {
      location.kind = Location::TOOLCHAIN;
    } else if (p[4].size > length &&
               memcmp(p[4].data, Xctoolchain, length) == 0 &&
               p[4].data[length] == '/') {
      location.kind = Location::TOOLCHAIN;
      location.rest.assign(p[4].data + length + 1, p[4].size - length - 1);
    }

    location.app = p[0].str();
    return location;
  }

  if (!p[3].is("Platforms"))
    return location;

  // Platforms/<name>.platform/Developer/SDKs/<sdk>/<rest>
  Piece q[4];
  size_t qCount = split(p[4], 4, q);

  if (qCount < 4 || !q[0].endsWith(".platform") || q[0].size <= 9 ||
      !q[1].is("Developer") || !q[2].is("SDKs"))
    return location;

  location.kind = Location::SDK_ENTRY;
  location.app = p[0].str();
  location.platform.assign(q[0].data, q[0].size - 9);

  // q[3] is "<sdk>" or "<sdk>/<rest>".
  Piece r[2];
  size_t rCount = split(q[3], 2, r);
  location.sdk = r[0].str();

  if (rCount > 1)
    location.rest = r[1].str();

  return location;
}

bool mayContainSdk(const std::string &fullPath) {
  const Piece path = withoutDotSlash(fullPath);

  if (path.size == 0)
    return true;

  Piece p[5];
  size_t count = split(path, 5, p);

  // The installer packages of old images: the files of the directory, and
  // the bundles of the SDKs (Xcode 1 and 2) with their Contents directory.
  // Xcode 2.5 has them in Packages/Packages.
  if (p[0].is("Packages")) {
    if (count == 1)
      return true;

    size_t name = 1;

    if (p[1].is("Packages")) {
      if (count == 2)
        return true;

      name = 2;
    }

    return isSdkPackageName(p[name].str()) &&
           (count == name + 1 || (count == name + 2 &&
                                  p[name + 1].is("Contents")));
  }

  if (!isAppName(p[0]))
    return false;

  if (count == 1)
    return true;

  if (!p[1].is("Contents"))
    return false;

  if (count == 2)
    return true;

  if (!p[2].is("Developer"))
    return false;

  if (count == 3)
    return true;

  if (!p[3].is("Platforms") && !p[3].is("Toolchains"))
    return false;

  if (count == 4)
    return true;

  // Platforms/<name>.platform[/Developer[/SDKs[/...]]]
  if (p[3].is("Platforms")) {
    Piece q[4];
    size_t qCount = split(p[4], 4, q);

    if (!q[0].endsWith(".platform") || q[0].size <= 9)
      return false;

    if (qCount == 1)
      return true;

    if (!q[1].is("Developer"))
      return false;

    if (qCount == 2)
      return true;

    return q[2].is("SDKs");
  }

  // Toolchains/XcodeDefault.xctoolchain[/usr[/include[/c++...]]]
  Piece q[2];
  size_t qCount = split(p[4], 2, q);

  if (!q[0].is("XcodeDefault.xctoolchain"))
    return false;

  if (qCount == 1)
    return true;

  // What is kept is below usr/include/c++/v1, usr/lib/c++/v1 and
  // usr/share/man (see index.cpp): the directories on the way, and all that
  // is below them.
  const Piece rest = q[1];
  static const char *const Roots[] = {"usr/include/c++/v1", "usr/lib/c++/v1",
                                      "usr/share/man"};

  for (size_t i = 0; i < 3; i++) {
    const size_t length = strlen(Roots[i]);

    // A directory on the way to the root or inside it.
    if (rest.size <= length
            ? memcmp(Roots[i], rest.data, rest.size) == 0 &&
                  (rest.size == length || Roots[i][rest.size] == '/')
            : memcmp(rest.data, Roots[i], length) == 0 &&
                  rest.data[length] == '/')
      return true;
  }

  return false;
}

} // namespace sdk
