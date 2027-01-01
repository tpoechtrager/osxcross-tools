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

// NSStackView. Views with spacings or visibility priorities of their own are
// not implemented. Measured on macOS 27.3.

#include <cmath>
#include <string>
#include <vector>

#include "appkit/elements.h"
#include "appkit/views.h"
#include "shared/constraints.h"

namespace appkit {

namespace {

const struct {
  const char *orientation, *alignment;
  int64_t value, secondary; // NSStackViewAlignment and SecondaryAlignment
} Alignments[] = {
    {"horizontal", "top", 3, 1},
    {"horizontal", "centerY", 10, 3},
    {"horizontal", "bottom", 4, 4},
    {"horizontal", "firstBaseline", 12, 2},
    {"horizontal", "baseline", 11, 5},
    {"vertical", "leading", 5, 1},
    {"vertical", "centerX", 9, 3},
    {"vertical", "trailing", 6, 4},
};

// Without the attribute Apple's ibtool writes the older form of a stack view,
// so all of these have to be given.
bool readRequired(document::Reader &reader, const char *name,
                  std::string &value) {
  if (!reader.has(name)) {
    reader.refuseElement(std::string("without ") + name +
                         " is not supported");
    return false;
  }
  value = reader.text(name, "");
  return true;
}

// A number of a stack view. Apple's ibtool writes what it gets; only the
// range that was measured is accepted.
double readMeasured(document::Reader &reader, const char *name, double missing,
                    double lowest, double highest) {
  const double value = reader.number(name, missing);
  if (value < lowest || value > highest)
    reader.refuse(name);
  return value;
}

double readPriority(document::Reader &reader, const char *name,
                    double missing) {
  return readMeasured(reader, name, missing, -1000, 100000);
}

// Whether a content view of a window above the stack view does not resize with
// it. Apple's ibtool changes the mask of such a view.
bool isInFixedContent(const document::Node &node, nib::Builder &builder) {
  for (const document::Node *at = &node; at; at = at->getParent())
    if (builder.isFixedSize(*at))
      return true;
  return false;
}

// The spacing that stands for none of its own, as a float.
const double UsualSpacing = 3.4028234663852886e+38;

// A list of the document that has a number for each view: only the usual
// value was seen to have no effect on the NIB.
void readUsual(document::Reader &reader, const char *name,
               const char *element, double usual, nib::Builder &builder) {
  const document::Node *list = reader.child(name, "");
  if (!list)
    return;
  document::Reader values(*list, builder.getPass().problems);
  for (const document::Node *node : list->getChildren()) {
    document::Reader value(*node, builder.getPass().problems);
    if (node->getName() != element || value.number("value", 0) != usual)
      value.refuseElement("is not supported here");
  }
}

// One of the areas of a stack view, which holds its views.
resources::Object *
makeContainer(resources::Object &stackView,
              const std::vector<const document::Node *> &views,
              nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *container =
      graph.make("NSStackViewContainer", "NSStackViewContainer");
  container->setObject("NSNextResponder", nullptr);
  container->setObject("NSNibTouchBar", nullptr);
  container->setInteger("NSvFlags", 0x100); // autoresizes its subviews
  container->setObject("NSFrameSize", graph.text("NSString", "{0, 0}"));
  container->setBoolean("NSViewWantsBestResolutionOpenGLSurface", true);
  container->setBoolean("NSDoNotTranslateAutoresizingMask", true);
  container->setObject("IBNSSafeAreaLayoutGuide", nullptr);
  container->setObject("IBNSLayoutMarginsGuide", nullptr);
  container->setInteger("IBNSClipsToBounds", 0);
  container->setObject("NSStackViewContainerStackView", &stackView);
  container->setObject("NSStackViewContainerViewToCustomAfterSpaceMap",
                       nullptr);
  container->setObject("NSStackViewContainerVisibilityPriorities", nullptr);
  resources::Object *list = graph.list("NSMutableArray");
  for (const document::Node *view : views)
    if (resources::Object *object = builder.findObject(*view))
      list->append(object);
  container->setObject("NSStackViewContainerNonDroppedViews", list);
  return container;
}

// The views of the list of this name.
std::vector<const document::Node *> getViews(const document::Node &node,
                                             const std::string &name) {
  std::vector<const document::Node *> views;
  for (const document::Node *child : node.getChildren())
    if (child->getName() == name)
      views = child->getChildren();
  return views;
}

// A stack view with views has to be decoded before the connections.
void addEarlyConnector(const document::Node &node, resources::Object &object,
                       nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  // The priority says how many superviews there are. In an item of a tab view
  // that is not selected, the view of the item has none.
  int priority = 1000000;
  for (const document::Node *at = &node; at && builder.getSuperview(*at);
       at = getViewAbove(*at))
    priority -= 10;
  resources::Object *connector =
      graph.make("NSNibConnector", "NSNibConnector");
  connector->setObject("NSSource", &object);
  connector->setObject(
      "NSLabel",
      graph.text("NSString",
                 "Encoding NSStackView requires being decoded before other "
                 "connections with an early decoding order priority of " +
                     std::to_string(priority) + "."));
  builder.getEarlyConnectors().push_back({&node, priority, connector});
}

// Whether a constraint of the document is about the view or one below it.
bool isBoundBelow(const document::Node &node, const nib::Builder &builder) {
  if (builder.isBound(node))
    return true;
  for (const document::Node *view : getViewsBelow(node))
    if (isBoundBelow(*view, builder))
      return true;
  return false;
}

// Whether one is about the view, one below it or one above it.
bool isAnchored(const document::Node &node, const nib::Builder &builder) {
  for (const document::Node *at = getViewAbove(node); at;
       at = getViewAbove(*at))
    if (builder.isBound(*at))
      return true;
  return isBoundBelow(node, builder);
}

// An attribute of an element of the document, or nullptr.
const std::string *findAttribute(const document::Node &node,
                                 const std::string &name) {
  for (const auto &attribute : node.getAttributes())
    if (attribute.first == name)
      return &attribute.second;
  return nullptr;
}

// Whether Apple's ibtool takes a size of its own for the view, or keeps the
// one of the document where the view has none.
bool hasMeasuredSize(const document::Node &view) {
  const std::string &name = view.getName();
  if (name == "imageView") {
    const document::Node *cell =
        document::findChild(view, "imageCell", "cell");
    return cell && findAttribute(*cell, "image");
  }
  if (name == "stackView")
    return findAttribute(view, "distribution") && !getViewsBelow(view).empty();
  return name == "button" || name == "popUpButton" || name == "textField" ||
         name == "segmentedControl" || name == "slider" ||
         name == "progressIndicator";
}

// What the frame of the view has besides the size that a constraint gives:
// text fields have 2 points left and right, separators 2 points on both sides
// of their line. False for a separator that is as wide as high, which was not
// measured.
bool readInsets(const document::Node &view, const nib::Rect &frame,
                double &width, double &height) {
  width = view.getName() == "textField" ? 4 : 0;
  height = 0;
  const std::string *type = findAttribute(view, "boxType");
  if (view.getName() != "box" || !type || *type != "separator")
    return true;
  (frame.width > frame.height ? height : width) = 4;
  return frame.width != frame.height;
}

// The constraints of a view about its own size.
struct OwnSize {
  bool given = false;  // a required constraint has it
  bool fitting = true; // the frame has the size that the constraints say
};

// Every constraint of the view is looked at, whatever their order. Beside a
// required one, Apple's ibtool was seen to ignore one of a lower priority and
// inequalities about the same attribute.
OwnSize readOwnSize(const document::Node &view, shared::Attribute attribute,
                    const nib::Rect &frame, bool allDigits) {
  static const document::Choice Sizes[] = {
      {"width", shared::WIDTH}, {"height", shared::HEIGHT}, {nullptr, 0}};
  OwnSize size;
  double insetWidth, insetHeight;
  const bool measured = readInsets(view, frame, insetWidth, insetHeight);
  const double length = attribute == shared::WIDTH
                            ? frame.width - insetWidth
                            : frame.height - insetHeight;
  const document::Node *list = document::findChild(view, "constraints", "");
  if (!list)
    return size;
  const std::string *id = findAttribute(view, "id");
  bool decisive = false, decisiveFit = true, otherFit = true, strictFits = true;
  for (const document::Node *entry : list->getChildren()) {
    const std::string *first = findAttribute(*entry, "firstItem");
    const std::string *second = findAttribute(*entry, "secondItem");
    if ((first && (!id || *first != *id)) ||
        (second && (!id || *second != *id)))
      continue;
    // What is wrong with a constraint is reported where they are compiled.
    document::Problems ignored;
    document::Reader reader(*entry, ignored);
    shared::Constraint constraint;
    if (!shared::readConstraint(reader, Sizes, constraint, allDigits) ||
        constraint.firstAttribute != attribute)
      continue;
    const bool placeholder = reader.flag("placeholder", false);
    if (second) {
      // The aspect ratio, which was not seen to give way.
      const double other = constraint.secondAttribute == shared::WIDTH
                               ? frame.width - insetWidth
                               : frame.height - insetHeight;
      strictFits = strictFits &&
                   std::fabs(constraint.multiplier * other +
                             constraint.constant - length) < 1e-3;
      continue;
    }
    const bool fits =
        measured && (constraint.relation < 0   ? length <= constraint.constant
                     : constraint.relation > 0 ? length >= constraint.constant
                                               : length == constraint.constant);
    const bool required = !placeholder && !constraint.relation &&
                          constraint.priority >= 999;
    size.given = size.given || required;
    if (placeholder) {
      strictFits = strictFits && fits;
    } else if (required) {
      decisive = true;
      decisiveFit = decisiveFit && fits;
    } else {
      otherFit = otherFit && fits;
    }
  }
  size.fitting = strictFits && (decisive ? decisiveFit : otherFit);
  return size;
}

// Apple's ibtool lays out the views of a stack view with a distribution and
// gives a view without a size of its own another one. A size that the
// constraints of a view say takes the place of the one of its frame, in the
// view or, without a distribution, in the size of the stack view.
void checkSizes(document::Reader &reader,
                const std::vector<const document::Node *> &views, bool areas,
                const nib::Builder &builder) {
  const bool allDigits =
      shared::keepsAllDigits(builder.getPass().target, builder.isEmbedded());
  for (const document::Node *view : views) {
    // With its autoresizing mask as constraints a view keeps its frame.
    const std::string *translates =
        findAttribute(*view, "translatesAutoresizingMaskIntoConstraints");
    const nib::Rect *frame = builder.getPass().frames.find(*view);
    if (!translates || *translates != "NO" || !frame)
      continue;
    const OwnSize width = readOwnSize(*view, shared::WIDTH, *frame,
                                      allDigits);
    const OwnSize height = readOwnSize(*view, shared::HEIGHT, *frame,
                                      allDigits);
    // Without a distribution only an image view without an image needs a
    // size: it has no width in the size of the stack view.
    if (!hasMeasuredSize(*view) &&
        (!areas || view->getName() == "imageView") &&
        !(width.given && height.given))
      reader.refuseElement("with " + document::describe(*view) +
                           " without a width and height constraint of its "
                           "own is not supported");
    else if (!width.fitting || !height.fitting)
      reader.refuseElement("with " + document::describe(*view) +
                           " of another size than its constraints is not "
                           "supported");
  }
}

} // unnamed namespace

void fillStackView(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  const ViewClass view = {0, 250, 250, false};
  fillViewKeys(reader, object, view, builder);
  if (isInFixedContent(node, builder))
    reader.refuseElement("in a content view that does not resize with its "
                         "window is not supported");

  // With a distribution the views are subviews, without one they are in
  // areas.
  const std::vector<const document::Node *> stacked = getViewsBelow(node);
  if (!stacked.empty())
    addEarlyConnector(node, object, builder);
  const bool areas = !stacked.empty() && !reader.has("distribution");
  for (const document::Node *child : node.getChildren())
    if (!stacked.empty() && isViewList(*child) &&
        areas == (child->getName() == "subviews"))
      reader.refuseElement("has a list of views that is not supported here");
  if (areas) {
    size_t last = 0;
    for (const document::Node *child : node.getChildren())
      for (size_t i = 0; i < 3; ++i)
        if (child->getName() == StackViewAreas[i]) {
          if (i + 1 <= last)
            reader.refuseElement("with its areas in another order is not "
                                 "supported");
          last = i + 1;
        }
  }
  // Apple's ibtool lays the views out, which only a document with constraints
  // makes a matter of the frames.
  if (!stacked.empty() && !isAnchored(node, builder))
    reader.refuseElement("with views and no constraints about it, them or a "
                         "view above it is not supported");
  checkSizes(reader, stacked, areas, builder);
  const document::Choice orientations[] = {
      {"horizontal", 0}, {"vertical", 1}, {nullptr, 0}};
  const int64_t orientation = reader.choice("orientation", orientations, 0);
  std::string alignment, horizontal, vertical, distribution;
  if (!readRequired(reader, "orientation", alignment) ||
      !readRequired(reader, "alignment", alignment) ||
      (!areas && !readRequired(reader, "distribution", distribution)) ||
      !readRequired(reader, "horizontalStackHuggingPriority", horizontal) ||
      !readRequired(reader, "verticalStackHuggingPriority", vertical))
    return;
  const document::Choice distributions[] = {
      {"fill", 0},          {"fillEqually", 1},    {"fillProportionally", 2},
      {"equalSpacing", 3},  {"equalCentering", 4}, {nullptr, 0}};
  const int64_t filled =
      areas ? 0 : reader.choice("distribution", distributions, 0);

  bool known = false;
  for (const auto &entry : Alignments) {
    if (entry.orientation != std::string(orientation ? "vertical"
                                                     : "horizontal") ||
        entry.alignment != alignment)
      continue;
    object.setInteger("NSStackViewOrientation", orientation);
    object.setInteger("NSStackViewSecondaryAlignment", entry.secondary);
    object.setInteger("NSStackViewAlignment", entry.value);
    known = true;
  }
  if (!known) {
    reader.refuseElement("with this alignment is not supported");
    return;
  }
  object.setNumber(
      "NSStackViewVerticalClippingResistance",
      readPriority(reader, "verticalClippingResistancePriority",
                   1000));
  object.setNumber(
      "NSStackViewHorizontalClippingResistance",
      readPriority(reader, "horizontalClippingResistancePriority",
                   1000));
  object.setNumber(
      "NSStackViewVerticalHugging",
      readPriority(reader, "verticalStackHuggingPriority", 0));
  object.setNumber(
      "NSStackViewHorizontalHugging",
      readPriority(reader, "horizontalStackHuggingPriority", 0));
  object.setNumber("NSStackViewSpacing",
                   readMeasured(reader, "spacing", 8, -5, 1000));
  if (areas || filled == 3)
    object.setBoolean("NSStackViewHasEqualSpacing", !areas);
  if (!areas)
    object.setInteger("NSStackViewdistribution", filled);

  const document::Node *insets = reader.child("edgeInsets", "edgeInsets");
  for (const char *edge : {"top", "left", "right", "bottom"}) {
    double inset = 0;
    if (insets) {
      document::Reader given(*insets, builder.getPass().problems);
      inset = readMeasured(given, edge, 0, 0, 1000);
    }
    object.setNumber(std::string("NSStackViewEdgeInsets.") + edge, inset);
  }
  readUsual(reader, "visibilityPriorities", "integer", 1000, builder);
  readUsual(reader, "customSpacing", "real", UsualSpacing, builder);

  if (areas) {
    const char *const keys[] = {"NSStackViewBeginningContainer",
                                "NSStackViewMiddleContainer",
                                "NSStackViewEndContainer"};
    for (size_t i = 0; i < 3; ++i)
      object.setObject(keys[i],
                       makeContainer(object, getViews(node, StackViewAreas[i]),
                                     builder));
  } else if (!stacked.empty()) {
    object.setObject("NSStackViewBeginningContainer",
                     makeContainer(object, stacked, builder));
  }
  object.setBoolean("NSStackViewDetachesHiddenViews",
                    reader.flag("detachesHiddenViews", false));
  object.setBoolean("NSStackViewHasFlatViewHierarchy", true);
}

} // namespace appkit
