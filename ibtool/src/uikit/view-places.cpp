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

#include "uikit/view-places.h"

#include <algorithm>
#include <deque>
#include <tuple>

namespace uikit {

std::map<const document::Node *, int64_t>
placeViews(const document::Node &view, bool byLevel, bool prototype) {
  std::map<const document::Node *, int64_t> places{{&view, 0}};
  std::deque<const document::Node *> pending{&view};
  const auto place = [&](const document::Node *node) {
    places.emplace(node, int64_t(places.size()));
    pending.push_back(node);
  };
  while (!pending.empty()) {
    const document::Node *node = byLevel ? pending.front() : pending.back();
    if (byLevel)
      pending.pop_front();
    else
      pending.pop_back();
    for (const document::Node *child : node->getChildren())
      if (child->getName() == "subviews") {
        std::vector<const document::Node *> subviews = child->getChildren();
        if (prototype)
          std::reverse(subviews.begin(), subviews.end());
        for (const document::Node *subview : subviews)
          place(subview);
      } else if (child->getKey() == "contentView")
        place(child);
  }
  return places;
}

std::vector<const document::Node *>
orderTemplates(const Archive &archive, document::Problems &problems) {
  // Each element with the number of the NIB that has it, the view's first, and
  // its place in that.
  std::map<const document::Node *, std::pair<size_t, int64_t>> levels;
  const auto add = [&](const document::Node &view, size_t part,
                       bool prototype) {
    for (const auto &place : placeViews(view, true, prototype))
      levels.emplace(place.first, std::make_pair(part, place.second));
  };
  add(*archive.principal, 0, archive.kind == Archive::CELL);
  for (size_t i = 0; i < archive.cells.size(); ++i)
    add(*archive.cells[i]->principal, i + 1, true);

  std::vector<std::tuple<size_t, int64_t, size_t, const document::Node *>>
      found;
  for (const document::Node *node : archive.outside) {
    if (node->getName() != "segue")
      continue;
    // The element of the <connections> of the <segue>.
    const auto level = levels.find(node->getParent()->getParent());
    if (level == levels.end())
      problems.add(*node, document::describe(*node) +
                              " of this element is not supported.");
    else
      found.emplace_back(level->second.first, level->second.second,
                         node->getIndex(), node);
  }
  std::sort(found.begin(), found.end());
  std::vector<const document::Node *> order;
  for (const auto &entry : found)
    order.push_back(std::get<3>(entry));
  return order;
}

} // namespace uikit
