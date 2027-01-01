/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_UIKIT_MEMBERS_H
#define OSXCROSS_IBTOOL_UIKIT_MEMBERS_H

#include <cstddef>
#include <map>
#include <vector>

#include "document/document.h"
#include "uikit/storyboard.h"

namespace uikit {

// Which archives have which objects.
class Members {
public:
  explicit Members(const std::vector<Archive> &archives);

  // The archives that have the object, ascending.
  std::vector<size_t> find(const document::Node *node) const;

private:
  std::map<const document::Node *, std::vector<size_t>> roots, excluded;
};

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_MEMBERS_H
