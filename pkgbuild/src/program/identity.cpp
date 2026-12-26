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

#include "program/identity.h"

#include <cstdint>

namespace program {

namespace {

// The version after 'version': its leading integer in 32 bits, plus one.
std::string nextVersion(const std::string &version) {
  uint32_t number = 0;
  size_t i = !version.empty() && (version[0] == '-' || version[0] == '+');

  for (; i < version.size() && version[i] >= '0' && version[i] <= '9'; ++i)
    number = number * 10 + static_cast<uint32_t>(version[i] - '0');

  if (!version.empty() && version[0] == '-')
    number = 0 - number;

  return std::to_string(static_cast<int32_t>(number + 1));
}

} // unnamed namespace

std::string setIdentity(const Options &options, const PayloadSource &source,
                        const package::PackageInfo *prior,
                        package::PackageInfo &info, std::ostream &out) {
  if (options.hasIdentifier) {
    info.identifier = options.identifier;
  } else if (prior) {
    info.identifier = prior->identifier;

    if (!options.quiet)
      out << "pkgbuild: Set package identifier to " << info.identifier
          << " from prior package\n";
  } else if (source.hasSingleComponent) {
    info.identifier = source.component.id;
  } else {
    return "No package identifier specified and not exactly one component to "
           "derive it from.";
  }

  if (options.hasPackageVersion) {
    info.version = options.packageVersion;
  } else if (prior) {
    info.version = nextVersion(prior->version);

    if (!options.quiet)
      out << "pkgbuild: Set package version to " << info.version
          << " by incrementing prior package version\n";
  } else if (options.hasIdentifier) {
    info.version = "0";
  } else {
    info.version = package::packageVersion(source.component);
  }

  if (options.hasInstallLocation) {
    info.hasInstallLocation = true;
    info.installLocation = options.installLocation;
  } else if (prior && prior->hasInstallLocation) {
    info.hasInstallLocation = true;
    info.installLocation = prior->installLocation;

    if (!options.quiet)
      out << "pkgbuild: Set install location to " << info.installLocation
          << " from prior package\n";
  }

  return info.identifier.empty() ? "the identifier is empty." : std::string();
}

} // namespace program
