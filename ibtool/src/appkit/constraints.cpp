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

// NSLayoutConstraint.
//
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

#include "appkit/constraints.h"
#include "appkit/views.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <tuple>

#include "appkit/elements.h"
#include "shared/constraints.h"

namespace appkit {

namespace {

const document::Choice Attributes[] = {
    {"leading", shared::LEADING},
    {"trailing", shared::TRAILING},
    {"top", shared::TOP},
    {"bottom", shared::BOTTOM},
    {"width", shared::WIDTH},
    {"height", shared::HEIGHT},
    {"centerX", shared::CENTER_X},
    {"centerY", shared::CENTER_Y},
    {"baseline", shared::BASELINE},
    {"firstBaseline", shared::FIRST_BASELINE},
    {nullptr, 0}};

// The place of an item in the group of another one: the classes, each with its
// own order of the first attribute.
enum ItemClass { DEEPER, VIEW, SIBLING };

typedef std::vector<shared::Attribute> Order;

int getRank(ItemClass itemClass, shared::Attribute attribute) {
  using namespace shared;
  // An item deeper in another subview has no size here.
  static const Order OfView = {CENTER_X, CENTER_Y, TRAILING, LEADING,
                                     WIDTH,    BOTTOM,   TOP,
                                     FIRST_BASELINE, BASELINE, HEIGHT};
  static const Order OfOthers = {
      CENTER_X,       TRAILING, LEADING, CENTER_Y, BOTTOM, TOP,
      FIRST_BASELINE, BASELINE, WIDTH,   HEIGHT};
  const Order &order = itemClass == VIEW ? OfView : OfOthers;
  return static_cast<int>(
      std::find(order.begin(), order.end(), attribute) - order.begin());
}

int getSecondRank(shared::Attribute attribute) {
  using namespace shared;
  static const Order Seconds = {
      TRAILING,       LEADING,  BOTTOM,   TOP,   CENTER_Y,
      FIRST_BASELINE, BASELINE, CENTER_X, WIDTH, HEIGHT};
  if (attribute == NONE)
    return -1;
  return static_cast<int>(std::find(Seconds.begin(), Seconds.end(), attribute) -
                          Seconds.begin());
}

bool isSize(shared::Attribute attribute) {
  return attribute == shared::WIDTH || attribute == shared::HEIGHT;
}

// Two different attributes that were seen together.
bool isPair(shared::Attribute first, shared::Attribute second) {
  using namespace shared;
  const auto is = [&](Attribute a, Attribute b) {
    return (first == a && second == b) || (first == b && second == a);
  };
  return is(LEADING, TRAILING) || is(TOP, BOTTOM) ||
         (first == BASELINE && second == FIRST_BASELINE);
}

bool isBaseline(shared::Attribute attribute) {
  return attribute == shared::BASELINE || attribute == shared::FIRST_BASELINE;
}

// An edge of a view, the only ones with a measured symbolic constant.
bool isEdgePair(shared::Attribute first, shared::Attribute second) {
  using namespace shared;
  return ((first == LEADING || first == TRAILING) &&
          (second == LEADING || second == TRAILING) &&
          !(first == TRAILING && second == LEADING)) ||
         (first == TOP && (second == TOP || second == BOTTOM)) ||
         (first == BOTTOM && second == BOTTOM);
}

// The elements whose subviews the constraints of the views around them can be
// about.
bool holdsViews(const std::string &name) {
  return name == "box" || name == "view" || name == "customView" ||
         name == "stackView" || name == "visualEffectView";
}

// The views from 'view' down to 'item', without 'view'; false if 'item' is not
// inside of 'view' through the subviews of views and custom views. The content
// view of a box stands for the box.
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

// Reads and checks one constraint of 'view'; false, with a problem, if it is
// not supported.
bool readEntry(const document::Node &node, const document::Node &view,
               nib::Builder &builder, Entry &entry) {
  document::Reader reader(node, builder.getPass().problems);
  entry.node = &node;
  shared::Constraint &constraint = entry.constraint;
  entry.first =
      reader.has("firstItem") ? reader.reference("firstItem") : &view;
  entry.second = reader.reference("secondItem");
  // The safe area of the view is an item like the view itself, but with no
  // frame or attributes of a view.
  const document::Node **items[] = {&entry.first, &entry.second};
  for (size_t i = 0; i < 2; ++i) {
    const document::Node *item = *items[i];
    entry.guides[i] = nullptr;
    if (item && item->getName() == "viewLayoutGuide" &&
        item->getParent() == &view)
      entry.guides[i] = item;
  }
  const bool read = shared::readConstraint(reader, Attributes, constraint);
  entry.placeholder = reader.flag("placeholder", false);
  entry.symbolic = reader.flag("symbolic", false);
  if (!read || !entry.first ||
      (entry.second == nullptr) !=
          (constraint.secondAttribute == shared::NONE)) {
    reader.refuseElement("is not of a supported kind");
    return false;
  }

  // A guide with a subview only; its own size and the view are not measured.
  if ((entry.guides[0] && (!entry.second || entry.second == &view)) ||
      (entry.guides[1] && entry.first == &view)) {
    reader.refuseElement("is not of a supported kind");
    return false;
  }

  const shared::Attribute attribute = constraint.firstAttribute;
  const shared::Attribute other = constraint.secondAttribute;
  ItemClass itemClass = VIEW;
  const document::Node *item = nullptr; // the other one
  std::vector<const document::Node *> path, otherPath;
  entry.group = nullptr;
  bool supported = true;

  if (!entry.second) {
    supported = isSize(attribute);
    if (entry.first != &view)
      entry.group = entry.first;
  } else if (entry.first == &view && entry.second == &view) {
    // The aspect ratio of the view.
    supported = isSize(attribute) && isSize(other) && attribute != other;
  } else {
    supported = entry.first != entry.second &&
                (attribute == other || isPair(attribute, other));
    // With the view first, only positions.
    supported = supported && !(entry.first == &view && isSize(attribute));
    entry.group = entry.first == &view ? entry.second : entry.first;
    item = entry.first == &view ? &view : entry.second;
  }

  if (supported && entry.group)
    supported = getPath(view, *entry.group, path);
  if (supported && item && item != &view) {
    // Apple's tool moves a constraint to the innermost view that has both
    // items; only one that is there already was measured.
    supported = getPath(view, *item, otherPath) && otherPath[0] != path[0];
    if (supported && path.size() == 1 && otherPath.size() == 1)
      itemClass = SIBLING;
    else if (supported && path.size() == 1 && !isSize(attribute))
      itemClass = DEEPER;
    else
      supported = false;
  }

  // Views have a frame; the parts of a scroll view and of a text view are
  // not measured.
  for (const document::Node *end : {&view, entry.group, item})
    if (end && end->getName() != "viewLayoutGuide" &&
        (!builder.getPass().frames.find(*end) || end->getName() == "textView"))
      supported = false;
  // The order compares the corner of a group with its parent: every frame of
  // those is needed before any two are compared.
  if (supported && entry.group &&
      entry.group->getName() != "viewLayoutGuide" &&
      !builder.getPass().frames.find(*getViewAbove(*entry.group)))
    supported = false;

  if (entry.symbolic)
    supported = supported && entry.second && constraint.multiplier == 1 &&
                isEdgePair(attribute, other);
  if (!isSize(attribute) && constraint.multiplier != 1)
    supported = false;
  if (!supported) {
    reader.refuseElement("is not of a supported kind");
    return false;
  }

  int rank;
  if (!entry.group) // of the view itself: width, height
    rank = attribute == shared::WIDTH ? 0 : 1;
  else
    rank = getRank(itemClass, attribute);
  const int relation = constraint.relation == -1  ? 0
                       : constraint.relation == 1 ? 1
                                                  : 2;
  entry.order = std::make_tuple(entry.group ? itemClass : 0, rank,
                                getSecondRank(other), constraint.priority,
                                relation);
  return true;
}

// Whether nothing but the ids differs.
bool isSame(const Entry &a, const Entry &b) {
  return a.first == b.first && a.second == b.second &&
         a.constraint.firstAttribute == b.constraint.firstAttribute &&
         a.constraint.multiplier == b.constraint.multiplier &&
         a.constraint.constant == b.constraint.constant &&
         a.symbolic == b.symbolic && a.order == b.order;
}

// Ids that are numbers come first, by their value; the others by bytes.
bool isBefore(const std::string &a, const std::string &b) {
  int64_t first = 0, second = 0;
  const bool number = document::parseInteger(a, first);
  if (number != document::parseInteger(b, second))
    return number;
  return number ? first < second : a < b;
}

struct Corner {
  double x, top, square; // of the top left, from that of the parent
};

Corner getCorner(const document::Node &view, const document::Node &parent,
                 const nib::Frames &frames) {
  const nib::Rect &rect = *frames.find(view);
  const double top = frames.find(parent)->height - rect.y - rect.height;
  return {rect.x, top, rect.x * rect.x + top * top};
}

bool isInside(const document::Node &view, const document::Node &parent,
              const nib::Frames &frames) {
  const nib::Rect &rect = *frames.find(view);
  const nib::Rect &outer = *frames.find(parent);
  return rect.x >= 0 && rect.y >= 0 && rect.x + rect.width <= outer.width &&
         rect.y + rect.height <= outer.height;
}

// -1 or 1 for the order of two constraints of 'view', 0 if it is not known.
int compare(const Entry &a, const Entry &b, const document::Node &view,
            const nib::Frames &frames) {
  if (a.group != b.group) {
    if (!a.group || !b.group)
      return a.group ? 1 : -1;
    std::vector<const document::Node *> first, second;
    getPath(view, *a.group, first);
    getPath(view, *b.group, second);
    if (std::find(second.begin(), second.end(), a.group) != second.end())
      return -1;
    if (std::find(first.begin(), first.end(), b.group) != first.end())
      return 1;
    // Deeper subviews of different views are not measured.
    if (first.size() != 1 || second.size() != 1)
      return 0;
    // The view, or the content view of the box.
    const bool g1 = a.group->getName() == "viewLayoutGuide";
    const bool g2 = b.group->getName() == "viewLayoutGuide";
    const document::Node &parent =
        g1 ? (g2 ? view : *getViewAbove(*b.group))
           : *getViewAbove(*a.group);
    // A guide counts as an empty view at the origin.
    const double height = frames.find(view)->height;
    const Corner one =
        g1 ? Corner{0, height, height * height}
           : getCorner(*a.group, parent, frames);
    const Corner two =
        g2 ? Corner{0, height, height * height}
           : getCorner(*b.group, parent, frames);
    if (one.square != two.square) {
      // Nearly equal distances are not measured.
      if (std::fabs(one.square - two.square) < 1e-6 * one.square)
        return 0;
      return one.square < two.square ? -1 : 1;
    }
    // Measured for subviews inside of the view only.
    if ((one.x != two.x || one.top != two.top) &&
        !((g1 || isInside(*a.group, parent, frames)) &&
          (g2 || isInside(*b.group, parent, frames))))
      return 0;
    if (one.x != two.x)
      return one.x < two.x ? -1 : 1;
    return isBefore(a.group->getID(), b.group->getID()) ? -1 : 1;
  }
  if (a.order != b.order)
    return a.order < b.order ? -1 : 1;
  if (!isSame(a, b))
    return 0;
  return isBefore(a.node->getID(), b.node->getID()) ? -1 : 1;
}

// Whether 'view' may have these constraints: one that holds views any that are
// supported, a control only its own size.
bool isOwner(const document::Node &view, const std::vector<Entry> &entries) {
  const std::string &name = view.getName();
  if (holdsViews(name))
    return true;
  if (name != "button" && name != "imageView" && name != "matrix" &&
      name != "popUpButton" && name != "progressIndicator" &&
      name != "scrollView" && name != "textField" && name != "comboBox" &&
      name != "secureTextField" && name != "searchField" && name != "slider" &&
      name != "segmentedControl" && name != "stepper" && name != "tokenField")
    return false;
  for (const Entry &entry : entries)
    if (entry.group)
      return false;
  return true;
}

// Whether a constraint of a view above 'view' is about 'view'.
bool isPlacedByViewAbove(const document::Node &view) {
  for (const document::Node *above = getViewAbove(view); above;
       above = getViewAbove(*above))
    for (const document::Node *list : above->getChildren()) {
      if (list->getName() != "constraints")
        continue;
      for (const document::Node *constraint : list->getChildren())
        for (const auto &attribute : constraint->getAttributes())
          if ((attribute.first == "firstItem" ||
               attribute.first == "secondItem") &&
              attribute.second == view.getID())
            return true;
    }
  return false;
}

bool holdsButtons(const document::Node &view) {
  for (const document::Node *child : view.getChildren())
    if (child->getName() == "button" || holdsButtons(*child))
      return true;
  return false;
}

// Reads the <constraints> list of 'view' into 'result' and tells the builder
// what its constraints are about. 'placeholders' gets the items of those.
void readList(const document::Node &view, const document::Node &list,
              nib::Builder &builder, Constraints &result,
              std::set<const document::Node *> &placeholders) {
  document::Problems &problems = builder.getPass().problems;
  document::Reader reader(list, problems);
  std::vector<Entry> entries;
  for (const document::Node *node : list.getChildren()) {
    if (node->getName() != "constraint") {
      problems.add(*node,
                   document::describe(*node) + " is not supported here.");
      continue;
    }
    Entry entry = Entry();
    if (!document::Reader(*node, problems).requireID() ||
        !readEntry(*node, view, builder, entry))
      continue;
    const bool aligned[] = {isBaseline(entry.constraint.firstAttribute),
                            isBaseline(entry.constraint.secondAttribute)};
    const document::Node *items[] = {entry.first, entry.second};
    for (size_t i = 0; i < 2; ++i) {
      if (!items[i])
        continue;
      builder.setConstrained(*items[i]);
      if (aligned[i])
        builder.setAligned(*items[i]);
      if (entry.placeholder) {
        // A guide is no view.
        if (items[i] != entry.guides[i])
          placeholders.insert(items[i]);
      } else {
        builder.setBound(*items[i]);
        if (entry.constraint.relation == 0)
          builder.addGiven(*items[i],
                           1u << (i ? entry.constraint.secondAttribute
                                    : entry.constraint.firstAttribute));
      }
    }
    for (const document::Node *guide : entry.guides)
      if (guide && !entry.placeholder)
        builder.setBound(*guide);
    entries.push_back(entry);
  }
  if (entries.empty())
    return;
  if (!isOwner(view, entries)) {
    problems.add(list, "The constraints of " + document::describe(view) +
                           " are not supported.");
    return;
  }
  // Apple's ibtool can move such a view to where its constraints put it with
  // the current sizes of its controls, of which buttons changed the most.
  if (view.getName() == "visualEffectView" && isPlacedByViewAbove(view) &&
      holdsButtons(view)) {
    problems.add(list, "Constraints of " + document::describe(view) +
                           " that a view above it places are not supported.");
    return;
  }

  // A placeholder has no object.
  for (const Entry &entry : entries)
    if (entry.placeholder)
      builder.leaveOut(*entry.node);
  entries.erase(std::remove_if(entries.begin(), entries.end(),
                               [](const Entry &e) { return e.placeholder; }),
                entries.end());
  if (entries.empty())
    return;
  builder.setLaidOut(view);

  const nib::Frames &frames = builder.getPass().frames;
  for (size_t i = 0; i < entries.size(); ++i)
    for (size_t j = 0; j < i; ++j)
      if (!compare(entries[i], entries[j], view, frames)) {
        problems.add(*entries[i].node,
                     "The order of two constraints is not known.");
        return;
      }
  std::sort(entries.begin(), entries.end(),
            [&](const Entry &a, const Entry &b) {
              return compare(a, b, view, frames) < 0;
            });
  result.views[view.getIndex()] = ViewList{&view, entries};
}

void readLists(const document::Node &node, nib::Builder &builder,
               Constraints &result,
               std::set<const document::Node *> &placeholders) {
  if (!builder.contains(node))
    return;
  document::Problems &problems = builder.getPass().problems;
  const nib::Element *element =
      nib::findElement(Elements, ElementCount, node.getName());
  size_t lists = 0;
  for (const document::Node *child : node.getChildren()) {
    if (child->getName() == "constraints") {
      // Constraints of a document without Auto Layout are not measured.
      if (!builder.getPass().head.autolayout)
        problems.add(*child,
                     "Constraints without Auto Layout are not supported.");
      else if (!element || !(element->roles & nib::IsView) || lists++)
        problems.add(*child, "<constraints> is not supported here.");
      else
        readList(node, *child, builder, result, placeholders);
    }
    readLists(*child, builder, result, placeholders);
  }
}

// Whether the content of a view gives it a size on this axis.
bool hasOwnSize(const document::Node &view, bool vertical) {
  const std::string &name = view.getName();
  if (name == "button" || name == "popUpButton")
    return true;
  if (name == "stackView")
    return !getViewsBelow(view).empty();
  if (name != "textField")
    return false;
  // An editable field has no width of its own.
  if (vertical)
    return true;
  for (const document::Node *cell : view.getChildren())
    for (const auto &attribute : cell->getAttributes())
      if (cell->getName() == "textFieldCell" && attribute.first == "editable" &&
          attribute.second == "YES")
        return false;
  return true;
}

} // unnamed namespace

bool hasGivenFrame(const document::Node &view, const nib::Builder &builder) {
  const unsigned given = builder.getGiven(view);
  const auto has = [given](shared::Attribute attribute) {
    return (given & (1u << attribute)) ? 1 : 0;
  };
  using namespace shared;
  const int horizontal = (has(LEFT) | has(LEADING)) +
                         (has(RIGHT) | has(TRAILING)) + has(CENTER_X);
  // A baseline is a position, but two positions give the size only without
  // it: the font gives its distance from the edges.
  const int edges = has(TOP) + has(BOTTOM) + has(CENTER_Y);
  const bool vertical = edges || has(BASELINE) || has(FIRST_BASELINE);
  return horizontal &&
         (horizontal >= 2 || has(WIDTH) || hasOwnSize(view, false)) &&
         vertical && (edges >= 2 || has(HEIGHT) || hasOwnSize(view, true));
}

void readConstraints(const std::vector<const document::Node *> &roots,
                     nib::Builder &builder, Constraints &constraints) {
  std::set<const document::Node *> placeholders;
  for (const document::Node *root : roots)
    readLists(*root, builder, constraints, placeholders);
  // Apple's ibtool lays out such a view, but there is nothing that says how.
  for (const document::Node *item : placeholders) {
    if (!builder.isBound(*item) && !isTranslated(*item))
      builder.getPass().problems.add(
          *item, document::describe(*item) +
                     " with placeholder constraints only is not supported.");
  }
}

void makeConstraints(const Constraints &constraints, nib::Builder &builder,
                     ViewConstraints &archived) {
  document::Problems &problems = builder.getPass().problems;
  resources::Graph &graph = builder.getGraph();
  for (const auto &view : constraints.views) {
    resources::Object *owner = builder.findObject(*view.second.view);
    if (!owner)
      continue;
    resources::Object *array = graph.list("NSArray");
    owner->setObject("NSViewConstraints", array);
    for (const Entry &entry : view.second.entries) {
      shared::Constraint constraint = entry.constraint;
      constraint.first = entry.guides[0]
                             ? builder.findPart(*entry.guides[0])
                             : builder.getObject(*entry.first);
      constraint.second =
          entry.guides[1]  ? builder.findPart(*entry.guides[1])
          : entry.second ? builder.getObject(*entry.second)
                         : nullptr;
      if (entry.symbolic)
        constraint.symbol = graph.text("NSString", "NSSpace");
      resources::Object *object = builder.compile(*entry.node);
      if (!object || !constraint.first ||
          (entry.second && !constraint.second)) {
        problems.add(*entry.node, "A constraint with this item is not "
                                  "supported.");
        continue;
      }
      shared::setConstraint(*object, constraint, true);
      array->append(object);
      builder.setParent(*entry.node, owner);
      archived[view.first].push_back(entry.node);
    }
  }
}

} // namespace appkit
