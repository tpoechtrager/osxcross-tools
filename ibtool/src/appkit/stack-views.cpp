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

#include <string>
#include <vector>

#include "appkit/elements.h"
#include "appkit/views.h"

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
  // The priority says how many superviews there are.
  int priority = 1000000;
  for (const document::Node *at = getViewAbove(node); at;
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

bool holdsButtons(const document::Node &node) {
  for (const document::Node *child : node.getChildren())
    if (child->getName() == "button" || holdsButtons(*child))
      return true;
  return false;
}

// Whether 'stack' is inside another stack view, in a view of <objects>, which
// no window sizes.
bool isNestedInTopLevelView(const document::Node &stack) {
  bool nested = false;
  const document::Node *top = &stack;
  for (const document::Node *at = stack.getParent();
       at && at->getName() != "objects"; at = at->getParent()) {
    nested = nested || at->getName() == "stackView";
    top = at;
  }
  return nested &&
         (top->getName() == "view" || top->getName() == "customView");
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

  // Apple's ibtool can give such a view another height than the document, for
  // the current sizes of the buttons.
  if (isNestedInTopLevelView(node) && holdsButtons(node))
    reader.refuseElement("with buttons in a stack view of a view without a "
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
