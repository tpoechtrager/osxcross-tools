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
#include <set>
#include <string>

#include "document/reader.h"
#include "shared/constraints.h"
#include "uikit/cells.h"
#include "uikit/constraint-order.h"
#include "uikit/guides.h"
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
    {"centerXWithinMargins", shared::CENTER_X_WITHIN_MARGINS},
    {"centerYWithinMargins", shared::CENTER_Y_WITHIN_MARGINS},
    {nullptr, 0}};

// The margin that the constant of the legacy form counts in.
bool getMargin(const document::Node &item, shared::Attribute attribute,
               nib::Builder &builder, double &margin) {
  margin = 0;
  if (attribute < shared::LEFT_MARGIN)
    return true;
  if (item.getName() == "viewLayoutGuide")
    return false;
  // Those of the content views of cells and of reusable views were only
  // measured in XIBs and prototypes.
  if (builder.getPass().head.storyboard && !builder.isPrototype() &&
      (isContentView(item) || item.getName() == "collectionReusableView"))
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
  // Apple rounds the half difference, each of the two items on its own.
  case shared::CENTER_X_WITHIN_MARGINS:
    margin = std::round((note.left - note.right) / 2);
    break;
  case shared::CENTER_Y_WITHIN_MARGINS:
    margin = std::round((note.top - note.bottom) / 2);
    break;
  default:
    margin = -note.bottom;
  }
  return true;
}

bool isItem(const document::Node &item, const nib::Builder &builder) {
  // A layout guide is in the NIB of the view of its controller.
  if (const document::Node *view = getGuideView(item))
    return builder.contains(*view);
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

bool isDimension(shared::Attribute attribute) {
  return attribute == shared::WIDTH || attribute == shared::HEIGHT;
}

// Of a layout guide, only its edges were measured.
bool isGuideSupported(const document::Node *item,
                      shared::Attribute attribute) {
  return !item || !getGuideView(*item) || attribute == shared::TOP ||
         attribute == shared::BOTTOM;
}

// The object of an item. The layout guides are made with the view of the
// controller, under their ids.
resources::Object *compileItem(const document::Node &item,
                               nib::Builder &builder) {
  return getGuideView(item) ? builder.getNamed(getGuideName(item))
                            : builder.compile(item);
}

bool isGuide(const document::Node &item) {
  return item.getName() == "viewLayoutGuide" ||
         item.getName() == "viewControllerLayoutGuide";
}

bool hasVariations(const document::Node &node) {
  for (const document::Node *child : node.getChildren())
    if (child->getName() == "variation")
      return true;
  return false;
}

void collectMaskedIds(const document::Node &node,
                      std::set<std::string> &ids) {
  if (node.getName() == "include" || node.getName() == "exclude")
    if (const std::string *reference = document::findValue(node, "reference"))
      ids.insert(*reference);
  for (const document::Node *child : node.getChildren())
    collectMaskedIds(*child, ids);
}

const std::set<std::string> &getMaskedIds(nib::Builder &builder) {
  const document::Node &root = builder.getPass().document.getRoot();
  Note &note = getNote(root, builder);
  if (!note.hasMaskedIds) {
    collectMaskedIds(root, note.maskedIds);
    note.hasMaskedIds = true;
  }
  return note.maskedIds;
}

// Whether size classes change the constraint or install one of the three.
bool hasSizeClasses(const document::Node &node, const document::Node &first,
                    const document::Node &second, nib::Builder &builder) {
  const std::set<std::string> &masked = getMaskedIds(builder);
  return hasVariations(node) || masked.count(node.getID()) ||
         masked.count(first.getID()) || masked.count(second.getID());
}

// The element that a constraint of 'node' is about if its <constraints> are
// of another: its items are one view, or one of them is in the other one,
// which then gets the constraint. Siblings keep it where it is. Null if it
// stays, or for a guide, size classes and what else was not measured.
const document::Node *findNewHolder(const document::Node &node,
                                    nib::Builder &builder) {
  const document::Document &document = builder.getPass().document;
  const document::Node *list = node.getParent();
  if (!list || !list->getParent() || !document::findValue(node, "secondItem"))
    return nullptr;
  const document::Node &holder = getConstrainedView(*list->getParent());
  const std::string *id = document::findValue(node, "firstItem");
  const document::Node *first = id ? document.find(*id) : &holder;
  const document::Node *second =
      document.find(*document::findValue(node, "secondItem"));
  if (!first || !second || isGuide(*first) || isGuide(*second))
    return nullptr;
  first = &getConstrainedView(*first);
  second = &getConstrainedView(*second);
  const document::Node *common = findCommonView(*first, *second);
  if (!common || common == &holder || (common != first && common != second) ||
      findCommonView(*common, holder) != &holder ||
      hasSizeClasses(node, *first, *second, builder))
    return nullptr;
  return common;
}

// Whether 'holder' keeps a constraint between two views of which neither is
// in the other one, although both are in a view below it.
bool isHeldAbove(const Entry &entry, const document::Node &common,
                 const document::Node &holder, nib::Builder &builder) {
  return entry.second && &common != entry.first && &common != entry.second &&
         !isGuide(*entry.first) && !isGuide(*entry.second) &&
         findCommonView(common, holder) == &holder &&
         !hasSizeClasses(*entry.node, *entry.first, *entry.second, builder);
}

// False if the constraint is refused or left out.
bool readEntry(const document::Node &node, const document::Node &holder,
               nib::Builder &builder, Entry &entry) {
  document::Reader reader(node, builder.getPass().problems);
  // A constraint that only the editor has.
  const bool placeholder = reader.yes("placeholder");
  entry.node = &node;
  shared::Constraint &constraint = entry.constraint;
  // A constraint that has moved names the view of its <constraints> by having
  // no first item.
  entry.first =
      reader.has("firstItem")
          ? reader.reference("firstItem")
          : &getConstrainedView(*node.getParent()->getParent());
  entry.second = reader.reference("secondItem");
  if (entry.first)
    entry.first = &getConstrainedView(*entry.first);
  if (entry.second)
    entry.second = &getConstrainedView(*entry.second);
  const bool supported = shared::readConstraint(
      reader, Attributes, constraint,
      shared::keepsAllDigits(builder.getPass().target, builder.isEmbedded()));
  entry.symbolic = reader.yes("symbolic");
  // Written by makeConstraint(), also for an empty one.
  reader.text("identifier", "");

  if (!supported || !entry.first || !isItem(*entry.first, builder) ||
      (entry.second && !isItem(*entry.second, builder)) ||
      (entry.second == nullptr) !=
          (constraint.secondAttribute == shared::NONE) ||
      (entry.symbolic && isDimension(constraint.firstAttribute)) ||
      // Only a dimension is without a second item, and none is equated with a
      // position.
      (entry.second ? isDimension(constraint.firstAttribute) !=
                          isDimension(constraint.secondAttribute)
                    : !isDimension(constraint.firstAttribute)) ||
      isMixed(constraint.firstAttribute, constraint.secondAttribute) ||
      !isGuideSupported(entry.first, constraint.firstAttribute) ||
      !isGuideSupported(entry.second, constraint.secondAttribute)) {
    reader.refuseElement("is not of a supported kind");
    return false;
  }
  // The number of a symbolic constraint is checked, and changes nothing.
  if (entry.symbolic)
    constraint.constant = 0;
  const document::Node *common = findCommonView(
      *entry.first, entry.second ? *entry.second : *entry.first);
  if (common != &holder &&
      !(common && isHeldAbove(entry, *common, holder, builder))) {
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
  if (!setPlace(entry, holder, relationRank, builder)) {
    reader.refuseElement("is not of a supported kind");
    return false;
  }
  return true;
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
  const double legacyConstant =
      constraint.constant + secondMargin - firstMargin;
  if (!std::isfinite(legacyConstant)) {
    problems.add(*entry.node, "A constraint with a constant this large is "
                              "not supported.");
    return nullptr;
  }
  // The safe area is made when a constraint needs it.
  constraint.first = compileItem(*entry.first, builder);
  constraint.second =
      entry.second ? compileItem(*entry.second, builder) : nullptr;
  resources::Object *object =
      constraint.first && (!entry.second || constraint.second)
          ? builder.compile(*entry.node)
          : nullptr;
  if (!object)
    return nullptr;

  // The margins have attributes of their own, and the older ones name the
  // edge and count the margin in the constant.
  const auto getEdge = [](shared::Attribute attribute) {
    if (attribute == shared::CENTER_X_WITHIN_MARGINS)
      return shared::CENTER_X;
    if (attribute == shared::CENTER_Y_WITHIN_MARGINS)
      return shared::CENTER_Y;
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
  // Equal identifiers of one NIB are one string.
  if (const std::string *identifier =
          document::findValue(*entry.node, "identifier")) {
    resources::Object *&string =
        builder.getNamed("constraint identifier " + *identifier);
    if (!string)
      string = builder.getGraph().text("NSString", *identifier);
    object->setObject("NSLayoutIdentifier", string);
  }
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
      const document::Node *holder = findNewHolder(node, builder);
      Note &note = getNote(node, builder);
      if (holder && !note.moved) {
        note.moved = true;
        getNote(*holder, builder).movedHere.push_back(&node);
      }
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
  std::vector<const document::Node *> nodes =
      getNote(holder, builder).movedHere;
  if (const document::Node *list = reader.child("constraints", "")) {
    document::Reader all(*list, builder.getPass().problems);
    for (const document::Node *node : list->getChildren())
      if (node->getName() == "constraint" && !getNote(*node, builder).moved)
        nodes.push_back(node);
  }

  std::vector<Entry> entries;
  for (const document::Node *node : nodes) {
    Entry entry = Entry();
    if (readEntry(*node, holder, builder, entry))
      entries.push_back(entry);
  }
  if (entries.empty())
    return objects;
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
