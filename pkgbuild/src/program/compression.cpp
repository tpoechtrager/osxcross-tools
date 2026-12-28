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
 *  exception for OpenSSL; see pkgbuild/COPYING.                       *
 ***********************************************************************/

#include "program/compression.h"

#include <string>
#include <vector>

namespace program {

namespace {

// Numbers with dots between them, the first at least 10; white space may
// stand before them.
bool parseVersion(const std::string &text, std::vector<unsigned> &numbers) {
  size_t i = 0;
  numbers.clear();

  while (i < text.size() && (text[i] == ' ' || text[i] == '\t'))
    ++i;

  while (true) {
    const size_t start = i;
    unsigned number = 0;

    for (; i < text.size() && text[i] >= '0' && text[i] <= '9' && i - start < 6;
         ++i)
      number = number * 10 + static_cast<unsigned>(text[i] - '0');

    if (i == start)
      return false;

    numbers.push_back(number);

    if (i == text.size())
      return numbers.front() >= 10;

    if (text[i++] != '.')
      return false;
  }
}

} // unnamed namespace

bool checkLargePayload(const Options &options, std::ostream &err) {
  if (!options.largePayload)
    return true;

  std::vector<unsigned> version;

  // An invalid version has a message of its own in applyCompression().
  if (options.hasMinimumVersion &&
      (!parseVersion(options.minimumVersion, version) || version[0] >= 12))
    return true;

  err << "pkgbuild: In order to use [--large-payload], you must specify "
         "[--min-os-version] where the version is 12.0 or later.\n";
  return false;
}

bool applyCompression(const Options &options,
                      package::ComponentSettings &settings, std::ostream &err) {
  std::vector<unsigned> version;

  if (options.hasMinimumVersion) {
    if (!parseVersion(options.minimumVersion, version)) {
      err << "pkgbuild: The version specified to --min-os-version is "
             "invalid.\n";
      return false;
    }

    settings.info.minimumSystemVersion = options.minimumVersion;
  }

  if (!options.hasCompression || options.compression == "legacy")
    return true;

  if (options.compression != "latest") {
    err << "pkgbuild: Unknown argument to --compression.\n";
    return false;
  }

  if (!options.hasMinimumVersion) {
    err << "pkgbuild: In order to use [--compression], you must specify "
           "[--min-os-version] so that pkgbuild knows what compression format "
           "to pick.\n";
    return false;
  }

  // Apple's pkgbuild reads a version with white space before it as older.
  const bool plain = options.minimumVersion[0] != ' ' &&
                     options.minimumVersion[0] != '\t';

  if (plain && (version[0] > 10 ||
                (version.size() > 1 && version[1] >= 10)))
    settings.compression = package::PAYLOAD_PBZX;

  return true;
}

} // namespace program
