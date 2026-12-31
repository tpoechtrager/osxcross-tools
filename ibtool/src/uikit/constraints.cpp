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
#include <cmath>
#include <cstdlib>
#include <string>
#include <tuple>

#include "document/reader.h"
#include "shared/constraints.h"
#include "uikit/cells.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

const document::Choice Attributes[] = {
    {"left", shared::LEFT},
    {"right", shared::RIGHT},
    {"top", shared::TOP},
    {"bottom", shared::BOTTOM},
    {"leading", shared::LEADING},
    {"trailing", shared::TRAILING},
    {"width", shared::WIDTH},
    {"height", shared::HEIGHT},
    {"centerX", shared::CENTER_X},
    {"centerY", shared::CENTER_Y},
    {"baseline", shared::BASELINE},
    {"firstBaseline", shared::FIRST_BASELINE},
    {"leftMargin", shared::LEFT_MARGIN},
    {"rightMargin", shared::RIGHT_MARGIN},
    {"topMargin", shared::TOP_MARGIN},
    {"bottomMargin", shared::BOTTOM_MARGIN},
    {"leadingMargin", shared::LEADING_MARGIN},
    {"trailingMargin", shared::TRAILING_MARGIN},
    {nullptr, 0}};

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
    shared::CENTER_X,        shared::RIGHT_MARGIN,
    shared::LEFT_MARGIN,     shared::RIGHT,
    shared::LEFT,            shared::TRAILING_MARGIN,
    shared::LEADING_MARGIN,  shared::TRAILING,
    shared::LEADING,         shared::CENTER_Y,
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
    shared::CENTER_X,        shared::RIGHT_MARGIN,
    shared::LEFT_MARGIN,     shared::RIGHT,
    shared::LEFT,            shared::TRAILING_MARGIN,
    shared::LEADING_MARGIN,  shared::TRAILING,
    shared::LEADING,         shared::WIDTH,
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
    const bool center = second == shared::CENTER_X ||
                        second == shared::CENTER_Y;
    rank = getRank(ViewOrder, center ? second : first);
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

// A constraint of the document, with what decides its place.
struct Entry {
  const document::Node *node;
  const document::Node *first, *second;
  // The item of the group and the other one; null for a constraint of the
  // view alone.
  const document::Node *group, *other;
  shared::Constraint constraint;
  bool symbolic;
  bool far;
  Key key;
};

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

// The lowest view that both items are in, or are.
const document::Node *findCommonView(const document::Node &first,
                                     const document::Node &second) {
  for (const document::Node *at = getItemView(first); at;
       at = getItemParent(*at))
    if (isInside(*getItemView(second), *at))
      return at;
  return nullptr;
}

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

// The place of 'item' as seen from 'view' around it. False without the frames.
bool getPlace(const document::Node &item, const document::Node &view,
              const nib::Builder &builder, double &x, double &y) {
  x = y = 0;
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

// The margin that the constant of the legacy form counts in.
bool getMargin(const document::Node &item, shared::Attribute attribute,
               nib::Builder &builder, double &margin) {
  margin = 0;
  if (attribute < shared::LEFT_MARGIN)
    return true;
  if (item.getName() == "viewLayoutGuide" || builder.getPass().head.storyboard)
    return false;
  const Note &note = getNote(item, builder);
  if (!note.hasMargins)
    return false;
  switch (attribute) {
  case shared::LEFT_MARGIN:
  case shared::LEADING_MARGIN:
    margin = note.left;
    break;
  case shared::RIGHT_MARGIN:
  case shared::TRAILING_MARGIN:
    margin = -note.right;
    break;
  case shared::TOP_MARGIN:
    margin = note.top;
    break;
  default:
    margin = -note.bottom;
  }
  return true;
}

bool isItem(const document::Node &item, const nib::Builder &builder) {
  if (!builder.contains(item))
    return false;
  if (item.getName() == "viewLayoutGuide")
    return item.getParent();
  const nib::Element *element = nib::findElement(
      builder.getPass().elements, builder.getPass().elementCount,
      item.getName());
  return element && (element->roles & nib::IsView);
}

// Apple's ibtool changes an attribute if a constraint has both an absolute and
// a directional one.
bool isMixed(shared::Attribute a, shared::Attribute b) {
  const auto isAbsolute = [](shared::Attribute attribute) {
    return attribute == shared::LEFT || attribute == shared::RIGHT ||
           attribute == shared::LEFT_MARGIN ||
           attribute == shared::RIGHT_MARGIN;
  };
  const auto isDirectional = [](shared::Attribute attribute) {
    return attribute == shared::LEADING || attribute == shared::TRAILING ||
           attribute == shared::LEADING_MARGIN ||
           attribute == shared::TRAILING_MARGIN;
  };
  return (isAbsolute(a) && isDirectional(b)) ||
         (isDirectional(a) && isAbsolute(b));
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

bool isDimension(shared::Attribute attribute) {
  return attribute == shared::WIDTH || attribute == shared::HEIGHT;
}

// False if the constraint is refused or left out.
bool readEntry(const document::Node &node, const document::Node &holder,
               nib::Builder &builder, Entry &entry) {
  document::Reader reader(node, builder.getPass().problems);
  // A constraint that only the editor has.
  const bool placeholder = reader.yes("placeholder");
  entry.node = &node;
  shared::Constraint &constraint = entry.constraint;
  entry.first = reader.has("firstItem") ? reader.reference("firstItem")
                                        : &holder;
  entry.second = reader.reference("secondItem");
  if (entry.first)
    entry.first = &getConstrainedView(*entry.first);
  if (entry.second)
    entry.second = &getConstrainedView(*entry.second);
  const bool supported = shared::readConstraint(reader, Attributes, constraint);
  entry.symbolic = reader.yes("symbolic");

  if (!supported || !entry.first || !isItem(*entry.first, builder) ||
      (entry.second && !isItem(*entry.second, builder)) ||
      (entry.second == nullptr) !=
          (constraint.secondAttribute == shared::NONE) ||
      (entry.symbolic && (reader.has("constant") ||
                          isDimension(constraint.firstAttribute))) ||
      // Only a dimension is without a second item, and none is equated with a
      // position.
      (entry.second ? isDimension(constraint.firstAttribute) !=
                          isDimension(constraint.secondAttribute)
                    : !isDimension(constraint.firstAttribute)) ||
      isMixed(constraint.firstAttribute, constraint.secondAttribute)) {
    reader.refuseElement("is not of a supported kind");
    return false;
  }
  if (findCommonView(*entry.first,
                     entry.second ? *entry.second : *entry.first) != &holder) {
    reader.refuseElement("belongs to another view than the one of its items");
    return false;
  }

  if (placeholder) {
    builder.leaveOut(node);
    return false;
  }

  const int relationRank = constraint.relation == -1  ? 0
                           : constraint.relation == 1 ? 1
                                                      : 2;
  if (entry.first == &holder &&
      (!entry.second || entry.second == &holder)) {
    entry.group = entry.other = nullptr;
    entry.key = makeOwnKey(constraint, relationRank);
    return true;
  }
  if (!entry.second) {
    reader.refuseElement("is not of a supported kind");
    return false;
  }
  entry.group = entry.first != &holder ? entry.first : entry.second;
  entry.other = entry.group == entry.first ? entry.second : entry.first;
  const Kind kind = getKind(*entry.group, *entry.other, holder);
  entry.far = kind == FAR;
  // Far items have the order of the attributes of the levels next to them.
  entry.key = makeKey(entry.far ? DEEPER : kind, constraint, relationRank);
  return true;
}

// Whether the order of two constraints with one key is known: the same items,
// by the ids.
bool isOrderKnown(const Entry &a, const Entry &b) {
  if (a.first != b.first || a.second != b.second)
    return false;
  // With different values the ids are not what decides.
  return a.symbolic == b.symbolic &&
         a.constraint.constant == b.constraint.constant &&
         a.constraint.multiplier == b.constraint.multiplier;
}

// Sorts the constraints of one view.
void sortEntries(std::vector<Entry> &entries, const nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  std::stable_sort(entries.begin(), entries.end(),
                   [](const Entry &a, const Entry &b) {
                     return isIdBefore(a.node->getID(), b.node->getID());
                   });
  std::vector<const document::Node *> groups;
  for (const Entry &entry : entries)
    if (entry.group && std::find(groups.begin(), groups.end(),
                                 entry.group) == groups.end())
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
  groups.swap(sorted);

  const auto rank = [&](const Entry &entry) {
    return entry.group ? std::find(groups.begin(), groups.end(), entry.group) -
                             groups.begin() + 1
                       : 0;
  };
  std::stable_sort(entries.begin(), entries.end(),
                   [&](const Entry &a, const Entry &b) {
                     return std::make_pair(rank(a), a.key) <
                            std::make_pair(rank(b), b.key);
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

resources::Object *makeConstraint(Entry &entry, nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  shared::Constraint &constraint = entry.constraint;
  const shared::Attribute first = constraint.firstAttribute;
  const shared::Attribute second = constraint.secondAttribute;
  double firstMargin = 0, secondMargin = 0;
  if (!getMargin(*entry.first, first, builder, firstMargin) ||
      (entry.second &&
       !getMargin(*entry.second, second, builder, secondMargin))) {
    problems.add(*entry.node, "A constraint to these margins is not "
                              "supported.");
    return nullptr;
  }
  const double constant = entry.symbolic ? 0 : constraint.constant;
  const double legacyConstant = constant + secondMargin - firstMargin;
  if (!std::isfinite(legacyConstant)) {
    problems.add(*entry.node, "A constraint with a constant this large is "
                              "not supported.");
    return nullptr;
  }
  // The safe area is made when a constraint needs it.
  constraint.first = builder.compile(*entry.first);
  constraint.second = entry.second ? builder.compile(*entry.second) : nullptr;
  resources::Object *object =
      constraint.first && (!entry.second || constraint.second)
          ? builder.compile(*entry.node)
          : nullptr;
  if (!object)
    return nullptr;

  // The margins have attributes of their own, and the older ones name the
  // edge and count the margin in the constant.
  const auto getEdge = [](shared::Attribute attribute) {
    return attribute < shared::LEFT_MARGIN
               ? attribute
               : static_cast<shared::Attribute>(
                     attribute - shared::LEFT_MARGIN + shared::LEFT);
  };
  if (entry.symbolic)
    constraint.symbol = builder.getGraph().text("NSString", "NSSpace");
  const shared::Legacy legacy = {getEdge(first), getEdge(second),
                                 legacyConstant};
  shared::setConstraint(*object, constraint, true, &legacy);
  Note &note = getNote(*entry.node, builder);
  note.references.push_back(constraint.first);
  if (constraint.second)
    note.references.push_back(constraint.second);
  return object;
}

} // unnamed namespace

// The views that a constraint of 'node' and below is about. A view is filled
// before the constraints of the views around it are read.
void findConstrained(const document::Node &node, nib::Builder &builder) {
  if (node.getName() == "constraint") {
    std::string first, second;
    for (const auto &attribute : node.getAttributes())
      if (attribute.first == "firstItem")
        first = attribute.second;
      else if (attribute.first == "secondItem")
        second = attribute.second;
    // A placeholder counts too, although it has no object. One about a guide
    // does not count for the view of the guide.
    const document::Node *list = node.getParent();
    if (list && list->getParent()) {
      const document::Document &document = builder.getPass().document;
      const document::Node *items[] = {
          first.empty() ? list->getParent() : document.find(first),
          second.empty() ? nullptr : document.find(second)};
      for (const document::Node *item : items)
        if (item)
          builder.setConstrained(*item);
    }
  }
  // A stack view constrains itself and the views that it arranges.
  if (node.getName() == "stackView")
    for (const document::Node *list : node.getChildren())
      if (list->getName() == "subviews" && !list->getChildren().empty()) {
        builder.setConstrained(node);
        for (const document::Node *view : list->getChildren())
          builder.setConstrained(*view);
      }
  for (const document::Node *child : node.getChildren())
    findConstrained(*child, builder);
}

std::vector<resources::Object *>
makeConstraints(const document::Node &holder, nib::Builder &builder,
                std::vector<const document::Node *> &named,
                const document::Node *listOwner) {
  std::vector<resources::Object *> objects;
  document::Reader reader(listOwner ? *listOwner : holder,
                          builder.getPass().problems);
  const document::Node *list = reader.child("constraints", "");
  if (!list)
    return objects;
  document::Reader all(*list, builder.getPass().problems);

  std::vector<Entry> entries;
  for (const document::Node *node : list->getChildren()) {
    if (node->getName() != "constraint")
      continue;
    Entry entry = Entry();
    if (readEntry(*node, holder, builder, entry))
      entries.push_back(entry);
  }
  sortEntries(entries, builder);

  for (Entry &entry : entries) {
    named.push_back(entry.first);
    if (entry.second)
      named.push_back(entry.second);
    if (resources::Object *object = makeConstraint(entry, builder)) {
      objects.push_back(object);
      getNote(listOwner ? *listOwner : holder, builder)
          .constraints.emplace_back(entry.node, object);
    }
  }
  return objects;
}

} // namespace uikit
