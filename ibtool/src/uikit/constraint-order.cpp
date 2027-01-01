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

#include "uikit/constraint-order.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>

#include "uikit/cells.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

// The order of the constraints of a view, as measured with Apple's ibtool
// 27.3 and random documents. First those of the view alone. The others are in
// groups by one of their items: the first item, or the second one if the first
// is the view. The groups follow the places of these items. Within a group,
// what the other item is to the one of the group decides first, then the
// attributes, the priority and the relation.
enum Kind {
  DEEPER,    // one level below the view around the item of the group
  SHALLOWER, // one level above the items in that view
  VIEW,      // the view that owns the constraint
  SIBLING,   // in the view around the item of the group, too
  FAR        // further away, where only the attributes of one item are sure
};

// The order of the attributes for each kind of the other item. DEEPER and
// SHALLOWER have the same.
const shared::Attribute SiblingOrder[] = {
    shared::CENTER_X_WITHIN_MARGINS,
    shared::CENTER_X,        shared::RIGHT_MARGIN,
    shared::LEFT_MARGIN,     shared::RIGHT,
    shared::LEFT,            shared::TRAILING_MARGIN,
    shared::LEADING_MARGIN,  shared::TRAILING,
    shared::LEADING,         shared::CENTER_Y_WITHIN_MARGINS,
    shared::CENTER_Y,
    shared::TOP_MARGIN,      shared::BOTTOM_MARGIN,
    shared::BOTTOM,          shared::TOP,
    shared::FIRST_BASELINE,  shared::BASELINE,
    shared::WIDTH,           shared::HEIGHT};

const shared::Attribute ViewOrder[] = {
    shared::CENTER_X,        shared::CENTER_Y,
    shared::RIGHT_MARGIN,    shared::LEFT_MARGIN,
    shared::RIGHT,           shared::LEFT,
    shared::TRAILING_MARGIN, shared::LEADING_MARGIN,
    shared::TRAILING,        shared::LEADING,
    shared::WIDTH,           shared::TOP_MARGIN,
    shared::BOTTOM_MARGIN,   shared::BOTTOM,
    shared::TOP,             shared::FIRST_BASELINE,
    shared::BASELINE,        shared::HEIGHT};

const shared::Attribute OtherOrder[] = {
    shared::CENTER_X_WITHIN_MARGINS,
    shared::CENTER_X,        shared::RIGHT_MARGIN,
    shared::LEFT_MARGIN,     shared::RIGHT,
    shared::LEFT,            shared::TRAILING_MARGIN,
    shared::LEADING_MARGIN,  shared::TRAILING,
    shared::LEADING,         shared::WIDTH,
    shared::CENTER_Y_WITHIN_MARGINS,
    shared::CENTER_Y,        shared::TOP_MARGIN,
    shared::BOTTOM_MARGIN,   shared::BOTTOM,
    shared::TOP,             shared::FIRST_BASELINE,
    shared::BASELINE,        shared::HEIGHT};

// Twice the position, so that there is room between two.
template <size_t size>
int getRank(const shared::Attribute (&order)[size],
            shared::Attribute attribute) {
  return static_cast<int>(2 * (std::find(order, order + size, attribute) -
                               order));
}

typedef std::tuple<int, int, int, int, int, int> Key;

// The key of a constraint of the view alone.
Key makeOwnKey(const shared::Constraint &constraint, int relationRank) {
  return Key(constraint.firstAttribute, constraint.secondAttribute,
             constraint.priority, relationRank, 0, 0);
}

// The key within a group.
Key makeKey(Kind kind, const shared::Constraint &constraint,
            int relationRank) {
  const shared::Attribute first = constraint.firstAttribute;
  const shared::Attribute second = constraint.secondAttribute;
  int rank, secondRank = 0, thirdRank = 0;
  if (kind == VIEW) {
    // The centers within margins have the places of the centers.
    const auto getPlain = [](shared::Attribute attribute) {
      if (attribute == shared::CENTER_X_WITHIN_MARGINS)
        return shared::CENTER_X;
      if (attribute == shared::CENTER_Y_WITHIN_MARGINS)
        return shared::CENTER_Y;
      return attribute;
    };
    const bool center = getPlain(second) == shared::CENTER_X ||
                        getPlain(second) == shared::CENTER_Y;
    rank = getRank(ViewOrder, getPlain(center ? second : first));
    secondRank = getRank(SiblingOrder, first);
    thirdRank = getRank(SiblingOrder, second);
  } else {
    rank = kind == SIBLING ? getRank(SiblingOrder, first)
                           : getRank(OtherOrder, first);
    secondRank = getRank(SiblingOrder, second);
    if (kind == SIBLING) {
      // Two different dimensions of siblings have places of their own.
      if (first == shared::WIDTH && second == shared::HEIGHT)
        rank = getRank(SiblingOrder, shared::LEADING) + 1;
      if (first == shared::HEIGHT && second == shared::WIDTH)
        rank = getRank(SiblingOrder, shared::WIDTH) - 1;
      if (second == shared::HEIGHT)
        secondRank = -2;
      else if (second == shared::WIDTH)
        secondRank = -1;
    } else if (second == shared::WIDTH || second == shared::HEIGHT) {
      secondRank = second - shared::WIDTH;
    }
  }
  return Key(kind, rank, secondRank, thirdRank, constraint.priority,
             relationRank);
}

// The view that 'item' of a constraint is, or whose safe area it is.
const document::Node *getItemView(const document::Node &item) {
  return item.getName() == "viewLayoutGuide"
             ? &getConstrainedView(*item.getParent())
             : &item;
}

// The view around 'item', null for one at the top.
const document::Node *getItemParent(const document::Node &item) {
  if (item.getName() == "viewLayoutGuide")
    return &getConstrainedView(*item.getParent());
  if (const document::Node *view = getGuideView(item))
    return view;
  if (isContentView(item))
    return item.getParent();
  const document::Node *list = item.getParent();
  return list && list->getName() == "subviews" ? list->getParent() : nullptr;
}

bool isInside(const document::Node &item, const document::Node &view) {
  for (const document::Node *at = &item; at; at = getItemParent(*at))
    if (at == &view)
      return true;
  return false;
}

} // unnamed namespace

const document::Node *getGuideView(const document::Node &item) {
  if (item.getName() != "viewControllerLayoutGuide")
    return nullptr;
  const document::Node *list = item.getParent();
  const document::Node *controller = list ? list->getParent() : nullptr;
  return controller ? document::findChild(*controller, "view", "view")
                    : nullptr;
}

// The lowest view that both items are in, or are.
const document::Node *findCommonView(const document::Node &first,
                                     const document::Node &second) {
  for (const document::Node *at = getItemView(first); at;
       at = getItemParent(*at))
    if (isInside(*getItemView(second), *at))
      return at;
  return nullptr;
}

// The place of 'item' as seen from 'view' around it. False without the frames.
bool getPlace(const document::Node &item, const document::Node &view,
              const nib::Builder &builder, double &x, double &y) {
  x = y = 0;
  // The top guide is at the origin of the view of the controller and the
  // bottom one at its lower edge, as measured by the order of the groups.
  if (const document::Node *root = getGuideView(item)) {
    const std::string *type = document::findValue(item, "type");
    const nib::Rect *frame = builder.getPass().frames.find(*root);
    if (root != &view || !type || !frame)
      return false;
    y = *type == "bottom" ? frame->height : 0;
    return true;
  }
  for (const document::Node *at = getItemView(item); at && at != &view;
       at = getItemParent(*at)) {
    const nib::Rect *frame = builder.getPass().frames.find(*at);
    if (!frame)
      return false;
    x += frame->x;
    y += frame->y;
  }
  return true;
}

namespace {

// The order of ids: numbers by value and before other ids.
bool isIdBefore(const std::string &a, const std::string &b) {
  const bool numberA = a.find_first_not_of("0123456789") == std::string::npos;
  const bool numberB = b.find_first_not_of("0123456789") == std::string::npos;
  if (numberA != numberB)
    return numberA;
  if (numberA && a.size() != b.size())
    return a.size() < b.size();
  return a < b;
}

// Whether the group of 'a' comes before that of 'b': the one nearer to the
// origin of the view that both are in, then the one further left. False for
// 'known' if that is not sure.
bool isGroupBefore(const document::Node &a, const document::Node &b,
                   const nib::Builder &builder, bool &known) {
  const document::Node *view = findCommonView(a, b);
  double ax = 0, ay = 0, bx = 0, by = 0;
  if (!view || !getPlace(a, *view, builder, ax, ay) ||
      !getPlace(b, *view, builder, bx, by)) {
    known = false;
    return false;
  }
  const double first = ax * ax + ay * ay, second = bx * bx + by * by;
  if (!std::isfinite(first) || !std::isfinite(second)) {
    known = false;
    return false;
  }
  if (first != second) {
    // How Apple rounds the distance is not measured.
    if (std::fabs(first - second) < 1e-6 * std::max(first, second))
      known = false;
    return first < second;
  }
  if (ax != bx)
    return ax < bx;
  return isIdBefore(a.getID(), b.getID());
}

// The element around 'item' as the order of constraints has it: the safe area
// of a collection view cell is not one of its content view.
const document::Node *getLevelParent(const document::Node &item) {
  return item.getName() == "viewLayoutGuide" ? item.getParent()
                                             : getItemParent(item);
}

// A safe area is one level below its view.
Kind getKind(const document::Node &group, const document::Node &other,
             const document::Node &holder) {
  if (&other == &holder)
    return VIEW;
  const document::Node *around = getLevelParent(group);
  const document::Node *parent = getLevelParent(other);
  if (parent == around)
    return SIBLING;
  if (parent && getLevelParent(*parent) == around)
    return DEEPER;
  if (around && parent == getLevelParent(*around))
    return SHALLOWER;
  return FAR;
}

} // unnamed namespace

bool setPlace(Entry &entry, const document::Node &holder, int relationRank,
              const nib::Builder &builder) {
  if (entry.first == &holder &&
      (!entry.second || entry.second == &holder)) {
    entry.group = entry.other = nullptr;
    entry.key = makeOwnKey(entry.constraint, relationRank);
    return true;
  }
  if (!entry.second)
    return false;
  entry.group = entry.first != &holder ? entry.first : entry.second;
  entry.other = entry.group == entry.first ? entry.second : entry.first;
  const Kind kind = getKind(*entry.group, *entry.other, holder);
  entry.far = kind == FAR;
  // Far items have the order of the attributes of the levels next to them.
  entry.key = makeKey(entry.far ? DEEPER : kind, entry.constraint,
                      relationRank);
  // Not measured for the view that owns the constraint and for far items.
  if (kind != VIEW && !entry.far)
    measureLine(entry, holder, builder);
  return true;
}

namespace {

// Whether the order of two constraints with one key is known.
bool isOrderKnown(const Entry &a, const Entry &b) {
  // Two constraints of the same items and values go by the ids.
  if (a.first == b.first && a.second == b.second && a.symbolic == b.symbolic &&
      a.constraint.constant == b.constraint.constant &&
      a.constraint.multiplier == b.constraint.multiplier)
    return true;
  if (!a.measured || !b.measured)
    return false;
  // The longer one comes first. How Apple rounds is not measured.
  if (a.length != b.length)
    return std::fabs(a.length - b.length) >
           1e-6 * std::max(a.length, b.length);
  // Of two as long, the ids decide where the other items are in one place.
  // Elsewhere something else can decide.
  const nib::Rect &f = a.otherFrame, &g = b.otherFrame;
  return f.x == g.x && f.y == g.y && f.width == g.width &&
         f.height == g.height &&
         a.constraint.multiplier == b.constraint.multiplier;
}

} // unnamed namespace

void sortEntries(std::vector<Entry> &entries, const nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  std::stable_sort(entries.begin(), entries.end(),
                   [](const Entry &a, const Entry &b) {
                     return isIdBefore(a.node->getID(), b.node->getID());
                   });
  std::vector<const document::Node *> groups;
  std::set<const document::Node *> seen;
  for (const Entry &entry : entries)
    if (entry.group && seen.insert(entry.group).second)
      groups.push_back(entry.group);

  // The comparison of two groups has a frame of its own, so it can go round
  // in circles and is not fit for sorting. Each pair is compared once: only in
  // an order without circles do no two groups have as many before them.
  bool known = true;
  std::vector<size_t> before(groups.size());
  for (size_t i = 0; i < groups.size(); ++i)
    for (size_t j = i + 1; j < groups.size(); ++j)
      ++before[isGroupBefore(*groups[i], *groups[j], builder, known) ? j : i];
  std::vector<const document::Node *> sorted(groups.size());
  for (size_t i = 0; i < groups.size(); ++i)
    if (sorted[before[i]])
      known = false;
    else
      sorted[before[i]] = groups[i];
  if (!known) {
    problems.add(*entries.front().node,
                 "The order of the constraints of these places is not known.");
    return;
  }
  std::map<const document::Node *, size_t> ranks;
  for (size_t i = 0; i < sorted.size(); ++i)
    ranks[sorted[i]] = i + 1;
  // Constraints of the view alone have no group and come first.
  const auto rank = [&](const Entry &entry) {
    return entry.group ? ranks.find(entry.group)->second : 0;
  };
  // The ids keep their order where nothing else decides.
  const auto place = [&](const Entry &entry) {
    return std::make_tuple(rank(entry), entry.key,
                           entry.measured ? -entry.length : 0.0);
  };
  std::stable_sort(entries.begin(), entries.end(),
                   [&](const Entry &a, const Entry &b) {
                     return place(a) < place(b);
                   });
  for (size_t i = 1; i < entries.size(); ++i)
    if (entries[i].group == entries[i - 1].group && entries[i].group &&
        (entries[i].far || entries[i - 1].far) &&
        entries[i].other != entries[i - 1].other)
      problems.add(*entries[i].node,
                   "The order of constraints to items this far apart is not "
                   "known.");
    else if (entries[i].group == entries[i - 1].group &&
        entries[i].key == entries[i - 1].key &&
        !isOrderKnown(entries[i - 1], entries[i]))
      problems.add(*entries[i].node,
                   "The order of two constraints of one kind is not known.");
}

} // namespace uikit
