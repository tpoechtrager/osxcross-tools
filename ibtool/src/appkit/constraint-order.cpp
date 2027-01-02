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

// The order of the constraints of a view in Apple's archive follows from the
// document. It was fitted to the reference outputs and checked with XIBs of
// random views and constraints on macOS 27.3 (Xcode 27.3). What that does not
// cover is refused.
//
//   - The constraints of the view with itself come first.
//   - Then one group for each subview that a constraint is about: its first
//     item, or the second one if the first is the view.
//   - The groups are ordered by the distance of the top left corner of the
//     subview from that of the view, then by x, then by the id. A subview comes
//     before what is inside of it.
//   - In a group: items deeper in another subview, then the view, then
//     siblings; in each of these by attribute, second attribute, priority and
//     relation.
//   - Constraints that are equal in everything are ordered by their ids.
//
// Constraints with one group and one such key go by the lines that Apple's
// editor draws for them (constraint-line.cpp): the longer one first, then the
// one that starts further from the top left of the view, then the ids. Where a
// line or its start is not known, the ids decide only for constraints that are
// equal in everything.
//
// Refused are, among others, two groups whose distances differ by less than a
// point without an equal corner, and views in a stack view: Apple's ibtool
// gives other results for some of these.

#include "appkit/constraint-order.h"
#include "appkit/views.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>

namespace appkit {

namespace {

// Ids that are numbers come first, by their value; the others by bytes.
bool isBefore(const std::string &a, const std::string &b) {
  int64_t first = 0, second = 0;
  const bool number = document::parseInteger(a, first);
  if (number != document::parseInteger(b, second))
    return number;
  return number ? first < second : a < b;
}

struct Corner {
  double x, top, square; // of the top left, from that of a view above
};

// The corner of 'item' as seen from 'above', which is a view around it or the
// item itself.
Corner getCorner(const document::Node &item, const document::Node &above,
                 const nib::Frames &frames) {
  double x = 0, top = 0;
  for (const document::Node *at = &item; at != &above; at = getViewAbove(*at)) {
    const nib::Rect &rect = *frames.find(*at);
    x += rect.x;
    top += frames.find(*getViewAbove(*at))->height - rect.y - rect.height;
  }
  return {x, top, x * x + top * top};
}

bool isInside(const document::Node &view, const document::Node &parent,
              const nib::Frames &frames) {
  const nib::Rect &rect = *frames.find(view);
  const nib::Rect &outer = *frames.find(parent);
  return rect.x >= 0 && rect.y >= 0 && rect.x + rect.width <= outer.width &&
         rect.y + rect.height <= outer.height;
}

// The views around 'item' up to 'view', nearest first, with the item itself.
// False without the frames of all of them, and for a stack view among them,
// which places its views itself.
bool getChain(const document::Node &view, const document::Node &item,
              const nib::Frames &frames,
              std::vector<const document::Node *> &chain) {
  chain.clear();
  for (const document::Node *at = &item; at; at = getViewAbove(*at)) {
    chain.push_back(at);
    if (!frames.find(*at) || (at != &item && at->getName() == "stackView"))
      return false;
    if (at == &view)
      return true;
  }
  return false;
}

} // unnamed namespace

bool holdsViews(const std::string &name) {
  return name == "box" || name == "view" || name == "customView" ||
         name == "stackView" || name == "visualEffectView";
}

bool getPath(const document::Node &view, const document::Node &item,
             std::vector<const document::Node *> &path) {
  path.clear();
  if (item.getName() == "viewLayoutGuide" && item.getParent() == &view) {
    path.push_back(&item);
    return true;
  }
  for (const document::Node *at = &item; at != &view;) {
    const document::Node *above = getViewAbove(*at);
    if (!above)
      return false;
    if (above->getName() == "box") {
      // The content view stands for the box, but not as an item.
      if (at == &item)
        return false;
      at = above;
      continue;
    }
    path.push_back(at);
    at = above;
    if (!holdsViews(at->getName()))
      return false;
  }
  std::reverse(path.begin(), path.end());
  return true;
}

namespace {

// -1 or 1 for the order of the groups of two constraints of 'view', 0 if it
// is not known.
int compareGroups(const Entry &a, const Entry &b, const document::Node &view,
                  const nib::Frames &frames) {
  if (!a.group || !b.group)
    return a.group ? 1 : -1;
  // A guide counts as an empty view at the origin of the view.
  const bool g1 = a.group->getName() == "viewLayoutGuide";
  const bool g2 = b.group->getName() == "viewLayoutGuide";
  const double height = frames.find(view)->height;
  Corner one = {0, height, height * height}, two = one;
  // Whether the groups are measured where they are equally far.
  bool inside1 = true, inside2 = true;
  std::vector<const document::Node *> first, second;
  if ((!g1 && !getChain(view, *a.group, frames, first)) ||
      (!g2 && !getChain(view, *b.group, frames, second)))
    return 0;
  // Both count from the nearest view that they are in, or are. A view is at
  // the corner of itself, so it comes before what is inside of it, but for one
  // at that very corner.
  const document::Node *common = &view;
  for (size_t i = 1; i <= std::min(first.size(), second.size()); ++i) {
    if (first[first.size() - i] != second[second.size() - i])
      break;
    common = first[first.size() - i];
  }
  if (!g1) {
    // A content view stands for its box.
    const document::Node &from =
        g2 && getViewAbove(*a.group)->getName() == "view"
            ? *getViewAbove(*a.group)
            : *common;
    one = getCorner(*a.group, from, frames);
    inside1 = a.group == common ||
              isInside(*a.group, *getViewAbove(*a.group), frames);
  }
  if (!g2) {
    const document::Node &from =
        g1 && getViewAbove(*b.group)->getName() == "view"
            ? *getViewAbove(*b.group)
            : *common;
    two = getCorner(*b.group, from, frames);
    inside2 = b.group == common ||
              isInside(*b.group, *getViewAbove(*b.group), frames);
  }
  if (one.square != two.square) {
    // Nearly equal distances are not measured. Which of the two is 'a' must
    // not matter.
    if (std::fabs(one.square - two.square) <
        1e-6 * std::max(one.square, two.square))
      return 0;
    return one.square < two.square ? -1 : 1;
  }
  // Measured for subviews inside of the view only.
  if ((one.x != two.x || one.top != two.top) && !(inside1 && inside2))
    return 0;
  if (one.x != two.x)
    return one.x < two.x ? -1 : 1;
  return isBefore(a.group->getID(), b.group->getID()) ? -1 : 1;
}

// The groups of 'entries' in their order; false if it is not known. A pair of
// groups counts from a view of its own, so the order of the pairs could go
// round in circles: only without do no two groups have as many before them.
bool rankGroups(const std::vector<Entry> &entries, const document::Node &view,
                const nib::Frames &frames,
                std::map<const document::Node *, size_t> &ranks,
                const document::Node *&where) {
  std::vector<const Entry *> groups;
  for (const Entry &entry : entries)
    if (ranks.emplace(entry.group, 0).second)
      groups.push_back(&entry);
  std::vector<bool> taken(groups.size());
  std::vector<size_t> before(groups.size());
  for (size_t i = 0; i < groups.size(); ++i)
    for (size_t j = i + 1; j < groups.size(); ++j) {
      const int order = compareGroups(*groups[i], *groups[j], view, frames);
      if (!order) {
        where = groups[j]->node;
        return false;
      }
      ++before[order < 0 ? j : i];
    }
  for (size_t i = 0; i < groups.size(); ++i) {
    if (taken[before[i]]) {
      where = groups[i]->node;
      return false;
    }
    taken[before[i]] = true;
    ranks[groups[i]->group] = before[i];
  }
  return true;
}

} // unnamed namespace

int getDepth(const document::Node &view, const document::Node &item) {
  int depth = 0;
  for (const document::Node *at = &item; at && at != &view;
       at = getViewAbove(*at))
    ++depth;
  return depth;
}

bool isHorizontal(shared::Attribute attribute) {
  return attribute == shared::LEFT || attribute == shared::RIGHT ||
         attribute == shared::LEADING || attribute == shared::TRAILING ||
         attribute == shared::WIDTH || attribute == shared::CENTER_X;
}

bool isEdge(shared::Attribute attribute) {
  return attribute == shared::LEFT || attribute == shared::RIGHT ||
         attribute == shared::LEADING || attribute == shared::TRAILING ||
         attribute == shared::TOP || attribute == shared::BOTTOM;
}

bool sortEntries(std::vector<Entry> &entries, const document::Node &view,
                 const nib::Frames &frames, document::Problems &problems) {
  const char *const unknown = "The order of two constraints is not known.";
  std::map<const document::Node *, size_t> ranks;
  const document::Node *where = nullptr;
  if (!rankGroups(entries, view, frames, ranks, where)) {
    problems.add(*where, unknown);
    return false;
  }
  // Where nothing else decides, the ids keep their order. Lines that are not
  // known only pass the check of the ties where that is so.
  std::sort(entries.begin(), entries.end(),
            [](const Entry &a, const Entry &b) {
              return isBefore(a.node->getID(), b.node->getID());
            });
  std::stable_sort(
      entries.begin(), entries.end(), [&](const Entry &a, const Entry &b) {
        const auto place = [&](const Entry &entry) {
          const Line &line = entry.line;
          return std::make_tuple(
              ranks.find(entry.group)->second, entry.order,
              line.measured ? -line.length : 0.0,
              line.placed ? -getDistance(entry) : 0.0);
        };
        return place(a) < place(b);
      });
  if (!hasKnownTies(entries, where)) {
    problems.add(*where, unknown);
    return false;
  }
  return true;
}

} // namespace appkit
