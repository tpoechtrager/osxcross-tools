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

#include "copy/policy.h"

#include <cerrno>
#include <utility>

#include "common/base/platform/attributes.h"
#include "common/base/util/text.h"

namespace copy {

bool Policy::keeps(const std::string &name) const {
  if (name == "com.apple.FinderInfo" || name == "com.apple.ResourceFork")
    return rsrc;

  if (name == "com.apple.quarantine")
    return quarantine || extattr;

  if (name == "com.apple.acl.text" && !acl)
    return false;

  if (util::startsWith(name, "com.apple."))
    return extattr || !reduced;

  return extattr;
}

bool Policy::archives(const std::string &name) const {
  if (name == "com.apple.FinderInfo" || name == "com.apple.ResourceFork")
    return rsrc;

  // With --rsrc and DITTONORSRC, Apple's tool archives them all.
  return (rsrc || !reduced) && (acl || name != "com.apple.acl.text");
}

bool readAttributes(intptr_t handle, const Policy &policy, Filter filter,
                    std::vector<platform::Attribute> &attributes) {
  std::vector<std::string> names;
  attributes.clear();

  if (!platform::listHandleAttributes(handle, names))
    return errno == ENOTSUP;

  for (const std::string &name : names) {
    if (!(policy.*filter)(name))
      continue;

    platform::Attribute attribute;
    attribute.name = name;

    if (!platform::readHandleAttribute(handle, name, attribute.data))
      return false;

    attributes.push_back(std::move(attribute));
  }

  return true;
}

} // namespace copy
