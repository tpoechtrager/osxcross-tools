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

#include "appkit/constraints.h"
#include "appkit/constraint-order.h"
#include "appkit/sized-scroll-views.h"
#include "appkit/spanning-buttons.h"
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
  const bool read = shared::readConstraint(
      reader, Attributes, constraint,
      shared::keepsAllDigits(builder.getPass().target, builder.isEmbedded()));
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

  if (entry.symbolic) { // Apple fails unless a space beside or aligned around.
    const bool around = entry.first == &view || entry.second == &view ||
                        entry.guides[0] || entry.guides[1];
    supported &= entry.second && constraint.multiplier == 1 &&
                 isEdgePair(attribute, other) &&
                 isSpace(attribute, other) != around &&
                 (around ? path.size() == 1 && itemClass != DEEPER
                         : itemClass == SIBLING);
  }
  supported &= isSize(attribute) || constraint.multiplier == 1;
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
  // Of items deeper than the one of the group, the deeper one comes first,
  // whatever the attributes are. The content view of a box is a level too.
  const int place = !entry.group         ? 0
                    : itemClass == DEEPER ? -getDepth(view, *item)
                                          : static_cast<int>(itemClass);
  entry.order = std::make_tuple(place, rank,
                                getSecondRank(other), constraint.priority,
                                relation);
  return true;
}

// Whether 'view' may have these constraints: one that holds views any that are
// supported, a control only its own size.
bool isOwner(const document::Node &view, const std::vector<Entry> &entries) {
  if (holdsViews(view.getName()))
    return true;
  const nib::Element *element =
      nib::findElement(Elements, ElementCount, view.getName());
  if (!(element->roles & nib::OwnsConstraints))
    return false;
  for (const Entry &entry : entries)
    if (entry.group)
      return false;
  return true;
}

// The value of an attribute of 'item' in the coordinates of 'view', which is
// the item or its superview, as Auto Layout counts: y goes down.
bool getValue(const document::Node &view, const document::Node &item,
              shared::Attribute attribute, const nib::Frames &frames,
              double &value) {
  const nib::Rect *outer = frames.find(view);
  const nib::Rect *frame = frames.find(item);
  if (!outer || !frame || (&item != &view && getViewAbove(item) != &view))
    return false;
  const nib::Rect rect =
      &item == &view ? nib::Rect{0, 0, frame->width, frame->height} : *frame;
  const double top = outer->height - rect.y - rect.height;
  switch (attribute) {
  case shared::LEFT:
  case shared::LEADING:
    value = rect.x;
    return true;
  case shared::RIGHT:
  case shared::TRAILING:
    value = rect.x + rect.width;
    return true;
  case shared::TOP:
    value = top;
    return true;
  case shared::BOTTOM:
    value = top + rect.height;
    return true;
  case shared::WIDTH:
    value = rect.width;
    return true;
  case shared::HEIGHT:
    value = rect.height;
    return true;
  case shared::CENTER_X:
    value = rect.x + rect.width / 2;
    return true;
  case shared::CENTER_Y:
    value = top + rect.height / 2;
    return true;
  default:
    return false;
  }
}

bool isWhole(double value) { return value == std::floor(value); }

bool hasWholeFrame(const document::Node &item, const nib::Frames &frames) {
  const nib::Rect *frame = frames.find(item);
  return frame && isWhole(frame->x) && isWhole(frame->y) &&
         isWhole(frame->width) && isWhole(frame->height);
}

// True if the frames meet the constraint of 'entry', which is in the list of
// 'view'. Apple's ibtool rounds the frames that it computes to whole points,
// so frames with fractions count as not met.
bool isMet(const Entry &entry, const document::Node &view,
           const nib::Frames &frames) {
  const shared::Constraint &constraint = entry.constraint;
  const document::Node &first = entry.guides[0] ? view : *entry.first;
  const document::Node *second =
      entry.guides[1] ? &view : entry.second;
  double value = 0, other = 0;
  if (entry.symbolic || !hasWholeFrame(view, frames) ||
      !hasWholeFrame(first, frames) ||
      (second && !hasWholeFrame(*second, frames)) ||
      !getValue(view, first, constraint.firstAttribute, frames, value) ||
      (second && !getValue(view, *second, constraint.secondAttribute, frames,
                           other)))
    return false;
  const double target = other * constraint.multiplier + constraint.constant;
  const double tolerance = 1e-6;
  if (constraint.relation > 0)
    return value > target - tolerance;
  if (constraint.relation < 0)
    return value < target + tolerance;
  // Only the rounding of a size by itself is known.
  return std::fabs(value - target) < tolerance ||
         (!second && value == std::floor(target + 0.5));
}

// True if a constraint of the superview makes the width or height 'attribute'
// of 'view' that of a sibling, which has a constant for it that its frame
// meets. Apple's ibtool then keeps the size, whatever a placeholder in the
// list of 'view' says. Both constraints have to be required.
bool isTiedToSize(const document::Node &view, shared::Attribute attribute,
                  const Constraints &constraints, const nib::Frames &frames) {
  const document::Node *superview = getViewAbove(view);
  const auto list = superview ? constraints.views.find(superview->getIndex())
                              : constraints.views.end();
  if (list == constraints.views.end())
    return false;
  const auto isRequired = [&](const Entry &e) {
    return e.constraint.relation == 0 && e.constraint.priority == 1000 &&
           e.constraint.firstAttribute == attribute && !e.symbolic;
  };
  for (const Entry &tie : list->second.entries) {
    const document::Node *other = tie.first == &view ? tie.second
                                  : tie.second == &view ? tie.first
                                                        : nullptr;
    if (!other || !isRequired(tie) || tie.constraint.multiplier != 1 ||
        tie.constraint.constant != 0 ||
        tie.constraint.secondAttribute != attribute ||
        !isMet(tie, *superview, frames))
      continue;
    const auto sizes = constraints.views.find(other->getIndex());
    if (sizes == constraints.views.end())
      continue;
    for (const Entry &size : sizes->second.entries)
      if (size.first == other && !size.second && isRequired(size) &&
          isMet(size, *other, frames))
        return true;
  }
  return false;
}

// Before macOS 15.0 Apple's ibtool gives the views the frames that their
// placeholder constraints ask for: the width of a root view of 480 becomes 300
// with a placeholder for it. Only a view that keeps its mask and is no root
// view keeps its size, and a view whose size a sibling gives.
bool keepsFrames(const Entry &entry, const document::Node &view,
                 const Constraints &constraints, const nib::Builder &builder) {
  const bool size = !entry.second && entry.first == &view;
  const nib::Frames &frames = builder.getPass().frames;
  if (size && !isRootView(view) && isTranslated(view))
    return true;
  return isMet(entry, view, frames) ||
         (size && isTiedToSize(view, entry.constraint.firstAttribute,
                               constraints, frames));
}

// The placeholder constraints of the lists, with the views of the lists.
typedef std::vector<std::pair<const document::Node *, Entry>> Placeholders;

// Reads the <constraints> list of 'view' into 'result' and tells the builder
// what its constraints are about. 'placeholders' gets the items of the
// placeholder constraints, which 'left' gets.
void readList(const document::Node &view, const document::Node &list,
              nib::Builder &builder, Constraints &result,
              std::set<const document::Node *> &placeholders,
              Placeholders &left, AllTies &ties) {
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
    addTies({entry.first, entry.second},
            {entry.guides[0], entry.guides[1]}, entry.constraint,
            entry.placeholder, ties);
    entries.push_back(entry);
  }
  if (entries.empty())
    return;
  if (!isOwner(view, entries)) {
    problems.add(list, "The constraints of " + document::describe(view) +
                           " are not supported.");
    return;
  }
  // In such documents Apple's ibtool can give views another size than the
  // document has, the one that the buttons need. Only a layout could tell.
  if (isRootView(view)) {
    if (const document::Node *child = findSpanningButton(view, entries)) {
      const std::string name = document::describe(*child);
      problems.add(list, "Constraints that tie the width of " +
                             document::describe(view) + " to " +
                             (child->getName() == "button" ||
                                      child->getName() == "popUpButton"
                                  ? name
                                  : "a button in " + name) +
                             " are not supported.");
      return;
    }
  }

  // A placeholder has no object.
  for (const Entry &entry : entries)
    if (entry.placeholder) {
      builder.leaveOut(*entry.node);
      left.push_back({&view, entry});
    }
  entries.erase(std::remove_if(entries.begin(), entries.end(),
                               [](const Entry &e) { return e.placeholder; }),
                entries.end());
  if (entries.empty())
    return;
  builder.setLaidOut(view);

  const nib::Frames &frames = builder.getPass().frames;
  // The lines of constraints of the view itself do not count.
  for (Entry &entry : entries)
    if (entry.group && entry.second && entry.first != &view &&
        entry.second != &view)
      measureLine(entry, view, frames);
  if (!sortEntries(entries, view, frames, problems))
    return;
  result.views[view.getIndex()] = ViewList{&view, entries};
}

void readLists(const document::Node &node, nib::Builder &builder,
               Constraints &result,
               std::set<const document::Node *> &placeholders,
               Placeholders &left, AllTies &ties) {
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
        readList(node, *child, builder, result, placeholders, left, ties);
    }
    readLists(*child, builder, result, placeholders, left, ties);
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
  Placeholders left;
  AllTies ties;
  for (const document::Node *root : roots)
    readLists(*root, builder, constraints, placeholders, left, ties);
  // Only now is every real constraint known.
  if (builder.getViewTarget() < target::Version(15, 0))
    for (const auto &entry : left)
      if (!keepsFrames(entry.second, *entry.first, constraints, builder))
        builder.getPass().problems.add(
            *entry.second.node,
            "A placeholder constraint that the frames of the document do not "
            "meet is not supported before macOS 15.0.");
  refuseSizedScrollViews(ties, builder);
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
