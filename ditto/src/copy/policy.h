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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_DITTO_COPY_POLICY_H
#define OSXCROSS_DITTO_COPY_POLICY_H

// Which extended attributes ditto keeps, as its options and DITTONORSRC say,
// and reading them.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"

namespace copy {

struct Policy {
  bool rsrc = true; // FinderInfo and the resource fork
  bool extattr = true;
  bool quarantine = true;
  bool acl = true;
  bool reduced = false; // --norsrc or DITTONORSRC

  // Whether a copy keeps the attribute of this name.
  bool keeps(const std::string &name) const;

  // Whether an archive gets and gives AppleDouble files at all.
  bool hasAppleDouble() const { return rsrc || !reduced; }

  // Whether an archive keeps the attribute: --noextattr and --noqtn have no
  // effect on archives.
  bool archives(const std::string &name) const;
};

typedef bool (Policy::*Filter)(const std::string &name) const;

// The attributes of an open file or directory that 'filter' accepts, sorted
// by name. Empty where the file system has no attributes. False with errno
// set.
bool readAttributes(intptr_t handle, const Policy &policy, Filter filter,
                    std::vector<platform::Attribute> &attributes);

} // namespace copy

#endif // OSXCROSS_DITTO_COPY_POLICY_H
