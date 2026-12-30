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
#include <cstdint>
#include <cstdio>
#include <string>
#include <tuple>

#include "document/reader.h"

namespace uikit {

namespace {

const document::Choice Attributes[] = {
    {"centerX", CENTER_X}, {"centerY", CENTER_Y}, {"width", WIDTH},
    {"height", HEIGHT},    {nullptr, 0}};

const document::Choice Relations[] = {
    {"lessThanOrEqual", -1}, {"greaterThanOrEqual", 1}, {nullptr, 0}};

int getRank(Attribute attribute) {
  switch (attribute) {
  case CENTER_X:
    return 1;
  case CENTER_Y:
    return 2;
  case WIDTH:
    return 3;
  case HEIGHT:
    return 4;
  default:
    return 0;
  }
}

// A constraint of the document, with what decides its place.
struct Entry {
  const document::Node *node;
  const document::Node *first, *second;
  Constraint constraint;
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

// A number of a multiplier. Apple's ibtool keeps the six significant digits
// that "%g" prints, and ignores the multiplier if the document or that form
// has an exponent.
bool parsePart(const std::string &text, double &value) {
  if (text.find_first_not_of("0123456789.") != std::string::npos ||
      !document::parseNumber(text, value))
    return false;
  char rounded[32];
  std::snprintf(rounded, sizeof(rounded), "%g", value);
  return document::parseNumber(rounded, value) &&
         std::string(rounded).find('e') == std::string::npos && value > 0;
}

// "0.75" or "32:35", with the precision of a float.
bool readMultiplier(document::Reader &reader, double &multiplier) {
  const std::string text = reader.text("multiplier", "1");
  const size_t colon = text.find(':');
  double value = 0, divisor = 1;
  if (!parsePart(text.substr(0, colon), value) ||
      (colon != std::string::npos &&
       !parsePart(text.substr(colon + 1), divisor))) {
    reader.refuse("multiplier");
    return false;
  }
  // Positive and finite: both parts are from 0.0001 to 999999.
  multiplier = static_cast<float>(value / divisor);
  return true;
}

// Which items and attributes are measured.
bool isMeasured(const Entry &entry, const document::Node &holder,
                const document::Node *child, const document::Node *guide) {
  const Constraint &constraint = entry.constraint;
  const bool size = constraint.firstAttribute == WIDTH ||
                    constraint.firstAttribute == HEIGHT;
  const bool secondSize = constraint.secondAttribute == WIDTH ||
                          constraint.secondAttribute == HEIGHT;
  // Of the subview itself: its width and height.
  if (entry.first == &holder && holder.getName() == "imageView") {
    if (!size)
      return false;
    if (!entry.second)
      return constraint.relation >= -1 && constraint.multiplier == 1;
    return entry.second == &holder && secondSize &&
           constraint.secondAttribute != constraint.firstAttribute;
  }
  // Between the subview and the view or its safe area.
  if (!child || !entry.second || entry.first == entry.second)
    return false;
  const document::Node *other =
      entry.first == child ? entry.second : entry.first;
  if (entry.first != child && entry.second != child)
    return false;
  if (other != &holder && other != guide)
    return false;
  return size ? secondSize
              : constraint.firstAttribute == constraint.secondAttribute;
}

bool readConstraint(const document::Node &node, const document::Node &holder,
                    const document::Node *child, const document::Node *guide,
                    nib::Builder &builder, Entry &entry) {
  document::Problems &problems = builder.getPass().problems;
  document::Reader reader(node, problems);
  if (!reader.requireID())
    return false;
  entry.node = &node;
  Constraint &constraint = entry.constraint;

  entry.first = reader.has("firstItem") ? reader.reference("firstItem")
                                        : &holder;
  entry.second = reader.reference("secondItem");
  constraint.firstAttribute = static_cast<Attribute>(
      reader.choice("firstAttribute", Attributes, NONE));
  constraint.secondAttribute = static_cast<Attribute>(
      reader.choice("secondAttribute", Attributes, NONE));
  constraint.relation = static_cast<int>(
      reader.choice("relation", Relations, 0));
  if (!readMultiplier(reader, constraint.multiplier))
    return false;
  constraint.constant = reader.number("constant", 0);
  const int64_t priority = reader.integer("priority", 1000);

  if (!entry.first || constraint.firstAttribute == NONE ||
      (entry.second == nullptr) != (constraint.secondAttribute == NONE) ||
      priority < 1 || priority > 1000 ||
      !isMeasured(entry, holder, child, guide)) {
    reader.refuseElement("is not of a supported kind");
    return false;
  }
  constraint.priority = static_cast<int>(priority);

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

void setConstraint(resources::Object &object, const Constraint &constraint,
                   bool archived) {
  object.setObject("NSFirstItem", constraint.first);
  object.setInteger("NSFirstAttributeV2", constraint.firstAttribute);
  object.setInteger("NSFirstAttribute", constraint.firstAttribute);
  if (constraint.relation)
    object.setInteger("NSRelation", constraint.relation);
  if (constraint.multiplier != 1)
    object.setNumber("NSMultiplier", constraint.multiplier);
  if (constraint.second)
    object.setObject("NSSecondItem", constraint.second);
  if (constraint.secondAttribute != NONE) {
    object.setInteger("NSSecondAttributeV2", constraint.secondAttribute);
    object.setInteger("NSSecondAttribute", constraint.secondAttribute);
  }
  if (constraint.constant != 0) {
    object.setNumber("NSConstantV2", constraint.constant);
    object.setNumber("NSConstant", constraint.constant);
  }
  object.setBoolean("NSShouldBeArchived", archived);
  if (constraint.priority != 1000)
    object.setInteger("NSPriority", constraint.priority);
}

std::vector<resources::Object *>
makeConstraints(const document::Node &holder, const document::Node *child,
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
    if (readConstraint(*node, holder, child, guide, builder, entry))
      entries.push_back(entry);
  }
  std::stable_sort(
      entries.begin(), entries.end(),
      [](const Entry &a, const Entry &b) { return a.order < b.order; });

  resources::Graph &graph = builder.getGraph();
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
    resources::Object *object =
        graph.make("NSLayoutConstraint", "NSLayoutConstraint");
    setConstraint(*object, entry.constraint, true);
    objects.push_back(object);
  }
  return objects;
}

} // namespace uikit
