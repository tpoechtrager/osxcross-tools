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

// What the order of the groups takes of one of them, found once.
struct Group {
  const Entry *entry;
  bool guide;
  // As getChain() gives it, and the corner as seen from each of its views.
  std::vector<const document::Node *> chain;
  std::vector<Corner> corners;
  bool inside;   // of the view above it
  bool measured; // frames of the whole chain, within the bounds
};

Group measureGroup(const Entry &entry, const document::Node &view,
                   const nib::Frames &frames) {
  Group group = {&entry, false, {}, {}, true, false};
  if (!entry.group)
    return group;
  group.guide = entry.group->getName() == "viewLayoutGuide";
  if (group.guide) {
    group.measured = isBounded(frames.find(view)->height);
    return group;
  }
  if (!getChain(view, *entry.group, frames, group.chain))
    return group;
  double x = 0, top = 0;
  group.corners.push_back({0, 0, 0});
  for (size_t i = 1; i < group.chain.size(); ++i) {
    const nib::Rect &rect = *frames.find(*group.chain[i - 1]);
    const double height = frames.find(*group.chain[i])->height;
    if (!isBounded(rect.x) || !isBounded(rect.y) || !isBounded(rect.width) ||
        !isBounded(rect.height) || !isBounded(height))
      return group;
    x += rect.x;
    top += height - rect.y - rect.height;
    if (!isBounded(x) || !isBounded(top))
      return group;
    group.corners.push_back({x, top, x * x + top * top});
  }
  group.inside = isInside(*entry.group, *group.chain[1], frames);
  group.measured = true;
  return group;
}

// -1 or 1 for the order of the groups of two constraints of 'view', 0 if it
// is not known.
int compareGroups(const Group &a, const Group &b, const document::Node &view,
                  const nib::Frames &frames) {
  if (!a.entry->group || !b.entry->group)
    return a.entry->group ? 1 : -1;
  if (!a.measured || !b.measured)
    return 0;
  // Both count from the nearest view that they are in, or are. A view is at
  // the corner of itself, so it comes before what is inside of it, but for one
  // at that very corner.
  size_t shared = 0;
  while (shared < std::min(a.chain.size(), b.chain.size()) &&
         a.chain[a.chain.size() - 1 - shared] ==
             b.chain[b.chain.size() - 1 - shared])
    ++shared;
  // Where the corner of 'one' counts from, and whether the group is measured
  // where the two are equally far. A guide counts as an empty view at the
  // origin of the view, and a content view then stands for its box.
  const auto place = [&](const Group &one, const Group &other, bool &inside) {
    if (one.guide) {
      const double height = frames.find(view)->height;
      inside = true;
      return Corner{0, height, height * height};
    }
    const bool box = other.guide && one.chain[1]->getName() == "view";
    const size_t from = box      ? 1
                        : shared ? one.chain.size() - shared
                                 : one.chain.size() - 1;
    inside = from == 0 || one.inside;
    return one.corners[from];
  };
  bool inside1 = true, inside2 = true;
  const Corner one = place(a, b, inside1), two = place(b, a, inside2);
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
  return isBefore(a.entry->group->getID(), b.entry->group->getID()) ? -1 : 1;
}

// The groups of 'entries' in their order; false if it is not known. A pair of
// groups counts from a view of its own, so the order of the pairs could go
// round in circles: only without do no two groups have as many before them.
bool rankGroups(const std::vector<Entry> &entries, const document::Node &view,
                const nib::Frames &frames,
                std::map<const document::Node *, size_t> &ranks,
                const document::Node *&where) {
  std::vector<Group> groups;
  for (const Entry &entry : entries)
    if (ranks.emplace(entry.group, 0).second)
      groups.push_back(measureGroup(entry, view, frames));
  std::vector<bool> taken(groups.size());
  std::vector<size_t> before(groups.size());
  for (size_t i = 0; i < groups.size(); ++i)
    for (size_t j = i + 1; j < groups.size(); ++j) {
      const int order = compareGroups(groups[i], groups[j], view, frames);
      if (!order) {
        where = groups[j].entry->node;
        return false;
      }
      ++before[order < 0 ? j : i];
    }
  for (size_t i = 0; i < groups.size(); ++i) {
    if (taken[before[i]]) {
      where = groups[i].entry->node;
      return false;
    }
    taken[before[i]] = true;
    ranks[groups[i].entry->group] = before[i];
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
