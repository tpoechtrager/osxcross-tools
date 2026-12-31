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

#include "uikit/constraints.h"

#include <algorithm>
#include <string>
#include <tuple>

#include "document/reader.h"
#include "shared/constraints.h"

namespace uikit {

namespace {

const document::Choice Attributes[] = {{"centerX", shared::CENTER_X},
                                       {"centerY", shared::CENTER_Y},
                                       {"width", shared::WIDTH},
                                       {"height", shared::HEIGHT},
                                       {nullptr, 0}};

int getRank(shared::Attribute attribute) {
  switch (attribute) {
  case shared::CENTER_X:
    return 1;
  case shared::CENTER_Y:
    return 2;
  case shared::WIDTH:
    return 3;
  case shared::HEIGHT:
    return 4;
  default:
    return 0;
  }
}

// A constraint of the document, with what decides its place.
struct Entry {
  const document::Node *node;
  const document::Node *first, *second;
  shared::Constraint constraint;
  // The order of Apple's ibtool: the constraints that begin with the safe
  // area, those between views, those that end with it; then the attributes,
  // the priority, and at most, at least, equal.
  std::tuple<int, int, int, int, int> order;
};

// The same constraint twice.
bool isSame(const Entry &a, const Entry &b) {
  return a.first == b.first && a.second == b.second &&
         a.constraint.multiplier == b.constraint.multiplier &&
         a.constraint.constant == b.constraint.constant &&
         a.order == b.order;
}

// Which items and attributes are measured.
bool isMeasured(const Entry &entry, const document::Node &holder,
                const std::vector<const document::Node *> &subviews,
                const document::Node *guide) {
  const auto isSubview = [&](const document::Node *node) {
    return std::find(subviews.begin(), subviews.end(), node) != subviews.end();
  };
  const shared::Constraint &constraint = entry.constraint;
  const bool size = constraint.firstAttribute == shared::WIDTH ||
                    constraint.firstAttribute == shared::HEIGHT;
  const bool secondSize = constraint.secondAttribute == shared::WIDTH ||
                          constraint.secondAttribute == shared::HEIGHT;
  // Of the subview itself: its width and height.
  if (entry.first == &holder && holder.getName() == "imageView") {
    if (!size)
      return false;
    if (!entry.second)
      return constraint.relation >= -1 && constraint.multiplier == 1;
    return entry.second == &holder && secondSize &&
           constraint.secondAttribute != constraint.firstAttribute;
  }
  // Between a subview and the view or its safe area.
  if (!entry.second || entry.first == entry.second)
    return false;
  const bool firstIsSubview = isSubview(entry.first);
  if (!firstIsSubview && !isSubview(entry.second))
    return false;
  const document::Node *other = firstIsSubview ? entry.second : entry.first;
  if (other != &holder && other != guide)
    return false;
  return size ? secondSize
              : constraint.firstAttribute == constraint.secondAttribute;
}

bool readEntry(const document::Node &node, const document::Node &holder,
               const std::vector<const document::Node *> &subviews,
               const document::Node *guide, document::Problems &problems,
               Entry &entry) {
  document::Reader reader(node, problems);
  entry.node = &node;
  shared::Constraint &constraint = entry.constraint;

  entry.first = reader.has("firstItem") ? reader.reference("firstItem")
                                        : &holder;
  entry.second = reader.reference("secondItem");
  const bool supported = shared::readConstraint(reader, Attributes, constraint);

  if (!supported || !entry.first ||
      (entry.second == nullptr) !=
          (constraint.secondAttribute == shared::NONE) ||
      !isMeasured(entry, holder, subviews, guide)) {
    reader.refuseElement("is not of a supported kind");
    return false;
  }

  const int group = guide && entry.first == guide    ? 0
                    : guide && entry.second == guide ? 2
                                                     : 1;
  const int relationRank = constraint.relation == -1  ? 0
                           : constraint.relation == 1 ? 1
                                                      : 2;
  entry.order = std::make_tuple(group, getRank(constraint.firstAttribute),
                                getRank(constraint.secondAttribute),
                                constraint.priority, relationRank);
  return true;
}

} // unnamed namespace

std::vector<resources::Object *>
makeConstraints(const document::Node &holder,
                const std::vector<const document::Node *> &subviews,
                const document::Node *guide, nib::Builder &builder,
                std::vector<const document::Node *> &named) {
  std::vector<resources::Object *> objects;
  document::Reader reader(holder, builder.getPass().problems);
  const document::Node *list = reader.child("constraints", "");
  if (!list)
    return objects;
  document::Reader all(*list, builder.getPass().problems);

  std::vector<Entry> entries;
  for (const document::Node *node : list->getChildren()) {
    if (node->getName() != "constraint")
      continue;
    Entry entry = Entry();
    if (readEntry(*node, holder, subviews, guide,
                  builder.getPass().problems, entry))
      entries.push_back(entry);
  }
  std::stable_sort(
      entries.begin(), entries.end(),
      [](const Entry &a, const Entry &b) { return a.order < b.order; });

  for (size_t i = 0; i < entries.size(); ++i) {
    Entry &entry = entries[i];
    if (i && entry.order == entries[i - 1].order &&
        !isSame(entry, entries[i - 1]))
      builder.getPass().problems.add(
          *entry.node, "The order of two constraints of one kind is not "
                       "known.");
    named.push_back(entry.first);
    if (entry.second)
      named.push_back(entry.second);
    // The safe area is made when a constraint needs it.
    entry.constraint.first = builder.getObject(*entry.first);
    entry.constraint.second =
        entry.second ? builder.getObject(*entry.second) : nullptr;
    if (!entry.constraint.first ||
        (entry.second && !entry.constraint.second)) {
      builder.getPass().problems.add(
          *entry.node, "A constraint with this item is not supported.");
      continue;
    }
    if (resources::Object *object = builder.compile(*entry.node)) {
      shared::setConstraint(*object, entry.constraint, true);
      objects.push_back(object);
    }
  }
  return objects;
}

} // namespace uikit
