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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_TARGET_TARGET_H
#define OSXCROSS_IBTOOL_TARGET_TARGET_H

// The system that a document is compiled for.

#include <string>
#include <vector>

namespace target {

enum Platform { MACOS, IOS };

struct Version {
  Version() : major(0), minor(0), patch(0) {}
  Version(int major, int minor, int patch = 0)
      : major(major), minor(minor), patch(patch) {}

  bool operator<(const Version &other) const;
  bool operator>=(const Version &other) const { return !(*this < other); }

  int major, minor, patch;
};

// "14", "10.13" or "10.13.4".
bool parseVersion(const std::string &text, Version &version);

struct Target {
  Target() : platform(MACOS), localized(false) {}

  Platform platform;
  Version deployment; // --minimum-deployment-target
  Version runtime;    // the oldest system that this NIB is for
  std::string module; // --module, may be empty
  bool localized;     // the document is in Base.lproj
};

// The systems to compile for: the deployment target and the later ones at
// which Apple's output changes.
std::vector<Version> getRuntimes(const Target &target);

} // namespace target

#endif // OSXCROSS_IBTOOL_TARGET_TARGET_H
