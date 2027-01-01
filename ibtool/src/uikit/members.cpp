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

#include "uikit/members.h"

#include <algorithm>
#include <set>

namespace uikit {

Members::Members(const std::vector<Archive> &archives) {
  for (size_t i = 0; i < archives.size(); ++i) {
    for (const document::Node *node : archives[i].part.roots)
      roots[node].push_back(i);
    for (const document::Node *node : archives[i].part.excluded)
      excluded[node].push_back(i);
  }
}

std::vector<size_t> Members::find(const document::Node *node) const {
  std::vector<size_t> found;
  std::set<size_t> decided;
  for (; node; node = node->getParent()) {
    const auto without = excluded.find(node);
    if (without != excluded.end())
      decided.insert(without->second.begin(), without->second.end());
    const auto with = roots.find(node);
    if (with != roots.end())
      for (size_t archive : with->second)
        if (decided.insert(archive).second)
          found.push_back(archive);
  }
  std::sort(found.begin(), found.end());
  return found;
}

} // namespace uikit
