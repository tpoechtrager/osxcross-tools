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

// NSView and what all views share, and the views of custom classes.

#include "appkit/views.h"
#include "appkit/tables.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "appkit/elements.h"
#include "appkit/flags.h"
#include "nib/custom-class.h"
#include "shared/values.h"
#include "target/class-names.h"

namespace appkit {

namespace {

// NSvFlags, with the bits of the autoresizing mask in views.h.
const uint32_t AutoresizesSubviews = 0x100;
const uint32_t NoFocusRing = 0x1000;
const uint32_t Hidden = 0x80000000;

// The priorities of a missing attribute.
const int MissingHugging = 250;
const int MissingResistance = 750;

// The mask of the element; 'given' says whether the document has one.
uint32_t readResizingMask(document::Reader &reader, nib::Builder &builder,
                          bool &given) {
  const uint32_t mask = readAutoresizingMask(reader, builder, given);
  // Without the element, a view of Auto Layout stays at the top left. Apple's
  // ibtool writes another mask without Auto Layout.
  if (given)
    return mask;
  if (!builder.getPass().head.autolayout)
    reader.refuseElement("without an autoresizing mask needs Auto Layout");
  return FlexibleMaxX | FlexibleMinY;
}

// Whether the archive of an object of this class can have the key.
bool hasKey(const resources::Object &object, const char *key) {
  for (const resources::KeyRule &rule : object.getRule()->keys)
    if (rule.name == key)
      return true;
  return false;
}

// NSHuggingPriority or NSAntiCompressionPriority: only if it is not the one
// of the class.
void setPriority(document::Reader &reader, const char *horizontal,
                 const char *vertical, int missing, int usualHorizontal,
                 int usualVertical, const char *key,
                 resources::Object &object, nib::Builder &builder) {
  // What a missing attribute stands for need not be what the class has.
  const int64_t h = reader.integer(horizontal, missing);
  const int64_t v = reader.integer(vertical, missing);
  if (h < 1 || h > 1000)
    reader.refuse(horizontal);
  if (v < 1 || v > 1000)
    reader.refuse(vertical);
  if (h == usualHorizontal && v == usualVertical)
    return;
  if (!hasKey(object, key))
    reader.refuse(h != usualHorizontal ? horizontal : vertical);
  else
    object.setObject(key, builder.getGraph().text(
                              "NSString", "{" + std::to_string(h) + ", " +
                                              std::to_string(v) + "}"));
}

// The subviews in the order of the document, or in the other one.
void addSubviews(document::Reader &reader, resources::Object &object,
                 bool emptySubviews, bool reverse, nib::Builder &builder) {
  const document::Node &owner = reader.getNode();
  const nib::Element *element =
      nib::findElement(Elements, ElementCount, owner.getName());
  for (const document::Node *list : owner.getChildren())
    if (element && nib::hasSubviewList(*element, list->getName()) &&
        reader.child(list->getName().c_str(), "")) {
      document::Reader views(*list, builder.getPass().problems);
    }
  std::vector<const document::Node *> children;
  if (!element || !(element->roles & nib::OwnSubviews))
    children = getSubviews(owner);
  if (children.empty() && !emptySubviews)
    return;
  if (reverse)
    std::reverse(children.begin(), children.end());

  resources::Object *list = builder.getGraph().list("NSMutableArray");
  object.setObject("NSSubviews", list);
  for (const document::Node *child : children) {
    builder.setSuperview(*child, &object);
    builder.setParent(*child, &object);
    if (resources::Object *view = builder.compile(*child))
      list->append(view);
  }
}

resources::Object *makeGuide(const char *identifier, nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *guide = graph.make("NSLayoutGuide", "NSLayoutGuide");
  guide->setObject("NSLayoutGuideIdentifier",
                   graph.text("NSString", identifier));
  guide->setBoolean("NSShouldBeArchived", true);
  guide->setBoolean("NSLayoutGuideNegativeSize", true);
  guide->setBoolean("NSLayoutGuideLockedToOwningView", true);
  guide->setObject("NSLayoutGuideSystemConstraints",
                   graph.list("NSMutableArray"));
  return guide;
}

// The guides of a view with a safe area in the document: that of the safe area
// and one of the margins. Without it, the keys are null.
void fillGuides(document::Reader &reader, resources::Object &object,
                nib::Builder &builder) {
  const document::Node *node = reader.child("viewLayoutGuide", "safeArea");
  if (!node) {
    object.setObject("IBNSSafeAreaLayoutGuide", nullptr);
    object.setObject("IBNSLayoutMarginsGuide", nullptr);
    return;
  }
  document::Reader(*node, builder.getPass().problems).requireID();
  if (!hasKey(object, "NSViewLayoutGuides"))
    reader.refuseElement("with a safe area is not supported");
  // Below 11.0 Apple's ibtool writes a second NIB for older systems.
  if (builder.getViewTarget() < target::Version(11, 0))
    reader.refuseElement("with a safe area is not supported below macOS 11.0");

  // From 15.0 on, Apple's ibtool archives only a guide that a constraint is
  // about.
  const bool all =
      builder.getPass().target.deployment < target::Version(15, 0);
  resources::Graph &graph = builder.getGraph();
  if (all || builder.isBound(*node)) {
    resources::Object *safe = makeGuide("NSViewSafeAreaLayoutGuide", builder);
    builder.setPart(*node, safe);
    resources::Object *list = graph.list("NSArray");
    list->append(safe);
    if (all)
      list->append(makeGuide("NSViewLayoutMarginsGuide", builder));
    object.setObject("NSViewLayoutGuides", list);
  }
  const char *const keys[] = {"IBNSSafeAreaLayoutGuide",
                              "IBNSLayoutMarginsGuide"};
  for (int i = 0; i < 2; ++i) {
    resources::Object *guide = graph.make("IBNSViewAutolayoutGuide",
                                          "IBNSViewAutolayoutGuide");
    guide->setInteger("IBNSLayoutGuideSystemType", 2 - i);
    object.setObject(keys[i], guide);
  }
}

// Whether "identifier" and "clipsToBounds" were measured on such a view. A
// table cell view reads its identifier itself, with that of its column.
bool takesNames(const std::string &element) {
  const char *const names[] = {
      "box",        "button",           "comboBox",         "customView",
      "imageView",  "matrix",           "outlineView",      "popUpButton",
      "scrollView", "searchField",      "secureTextField",  "segmentedControl",
      "slider",     "splitView",        "stackView",        "stepper",
      "tabView",    "tableView",        "textField",        "tokenField",
      "view",       "visualEffectView", "progressIndicator"};
  return std::find(std::begin(names), std::end(names), element) !=
         std::end(names);
}

// Whether one of the constraints of the view has no item but the view itself:
// one on its width or height, or with 'ratio' one between the two. A first item
// that is not named is the view.
bool hasOwnConstraint(const document::Node &view, bool ratio) {
  const document::Node *list = document::findChild(view, "constraints", "");
  if (!list)
    return false;
  for (const document::Node *constraint : list->getChildren()) {
    const std::string *first = document::findValue(*constraint, "firstItem");
    const std::string *second = document::findValue(*constraint, "secondItem");
    if ((!first || *first == view.getID()) &&
        (ratio ? second && *second == view.getID() : !second))
      return true;
  }
  return false;
}

// The keys without the subviews.
void fillViewBase(document::Reader &reader, resources::Object &object,
                  const ViewClass &view, nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  Flags flags(view.flags);
  bool given = false;
  uint32_t mask = readResizingMask(reader, builder, given);
  // What the document says of a content view of a window decides for the
  // stack views in it.
  if (node.getKey() == "contentView" && node.getParent() &&
      node.getParent()->getName() == "window" &&
      (!(mask & WidthSizable) || !(mask & HeightSizable)))
    builder.setFixedSize(node);
  // A box sizes its content view, whatever the document says.
  const bool boxContent =
      node.getParent() && node.getParent()->getName() == "box";
  // Apple's ibtool writes NSDoNotTranslateAutoresizingMask for a view that a
  // constraint is about, also a placeholder, and for a view of its own, but
  // not for a content view. The mask of such a view does not count, from
  // macOS 15.0 on only if it is a top-level view or has no mask.
  const bool keepsMask =
      given && builder.getViewTarget() >= target::Version(15, 0);
  // A stack view constrains its views, and itself if it distributes them.
  const document::Node *above = getViewAbove(node);
  const bool inStack = above && above->getName() == "stackView";
  const bool stacks = node.getName() == "stackView" &&
                      reader.has("distribution") &&
                      !getViewsBelow(node).empty();
  if (inStack && reader.flag("hidden", false))
    reader.refuse("hidden");
  const bool translates =
      reader.flag("translatesAutoresizingMaskIntoConstraints", true);
  // The view of a view controller is like a content view, but for a constraint
  // on its own size. Apple's ibtool leaves out one between its width and
  // height, and what it does with a view that translates its mask is not all
  // known.
  const bool controllerView = node.getParent()->getName() == "viewController";
  const bool ownSize = controllerView && hasOwnConstraint(node, false);
  if (controllerView && hasOwnConstraint(node, true))
    reader.refuseElement("with a constraint between its width and height is "
                         "not supported");
  if (ownSize && translates)
    reader.refuseElement("with a constraint on its size that translates its "
                         "autoresizing mask is not supported");
  const bool untranslated =
      !translates &&
      (builder.isConstrained(node) || inStack || stacks ||
       node.getParent()->getName() == "objects") &&
      (!controllerView || ownSize);
  if (untranslated && (!keepsMask || node.getParent()->getName() == "objects"))
    mask = FlexibleMaxX | FlexibleMinY;
  if (boxContent) {
    if (!reader.flag("translatesAutoresizingMaskIntoConstraints", true))
      reader.refuse("translatesAutoresizingMaskIntoConstraints");
    mask = WidthSizable | HeightSizable;
  }
  // A table in a scroll view follows its content view, whatever it says.
  if (isTable(node)) {
    if (!given || (mask && mask != (WidthSizable | HeightSizable)))
      reader.refuse("autoresizingMask");
    mask = WidthSizable | HeightSizable;
  }
  // A scroll view sizes its content view, which keeps no mask, whatever the
  // document says.
  if (node.getName() != "clipView")
    flags.set(mask);
  flags.set(AutoresizesSubviews,
            reader.flag("autoresizesSubviews", true));
  bool hidden = reader.flag("hidden", false);
  // Only a scroller gets a note before it is filled.
  if (node.getName() == "scroller")
    if (const auto *note =
            static_cast<const ScrollerNote *>(builder.findNote(node)))
      hidden = note->hidden;
  flags.set(Hidden, hidden);
  if (!flags.empty())
    object.setInteger("NSvFlags", flags.value());

  // Only measured for views that only hold others.
  if (node.getName() == "view" || node.getName() == "customView") {
    const double alpha = reader.number("alphaValue", 1);
    if (alpha < 0 || alpha > 1)
      reader.refuse("alphaValue");
    if (alpha != 1) {
      if (hasKey(object, "NSViewAlphaValue"))
        object.setNumber("NSViewAlphaValue", alpha);
      else
        reader.refuse("alphaValue");
    }
  }

  const nib::Rect *frame = builder.findFrame(node);
  if (!frame) {
    reader.refuseElement("without a frame is not supported");
  } else if (frame->x == 0 && frame->y == 0) {
    object.setObject("NSFrameSize",
                     builder.getGraph().text(
                         "NSString",
                         formatSize(frame->width, frame->height)));
  } else {
    object.setObject("NSFrame", builder.getGraph().text("NSString",
                                                        formatRect(*frame)));
  }

  resources::Object *superview = builder.getSuperview(node);
  object.setObject("NSNextResponder", superview);
  if (superview)
    object.setObject("NSSuperview", superview);

  // Set by the editor for a frame that does not fit the constraints. Apple's
  // ibtool keeps the frames of such a view. Without it, below macOS 15.0, it
  // places a tab or split view and the views in it by the constraints, which is
  // not reproduced: the editor marks what it saves itself.
  reader.yes("misplaced");
  // Has no effect.
  reader.flag("fixedFrame", false);
  // In a storyboard, the panes of a split view do not say it.
  if (untranslated && !(builder.getPass().head.storyboard && above &&
                        above->getName() == "splitView"))
    object.setBoolean("NSDoNotTranslateAutoresizingMask", true);

  // A scroller has a layer with and without "wantsLayer".
  if (reader.flag("wantsLayer", false) || node.getName() == "scroller")
    object.setBoolean("NSViewIsLayerTreeHost", true);
  object.setObject("NSNibTouchBar", nullptr);
  object.setBoolean("NSViewWantsBestResolutionOpenGLSurface", true);
  const bool named = takesNames(node.getName());
  if (named && reader.has("identifier"))
    object.setObject(
        "NSReuseIdentifierKey",
        builder.getGraph().text("NSString", reader.text("identifier", "")));
  setPriority(reader, "horizontalHuggingPriority", "verticalHuggingPriority",
              MissingHugging, view.horizontalHugging, view.verticalHugging,
              "NSHuggingPriority", object, builder);
  setPriority(reader, "horizontalCompressionResistancePriority",
              "verticalCompressionResistancePriority", MissingResistance,
              750, 750, "NSAntiCompressionPriority", object, builder);
  // Without the attribute, AppKit decides by the SDK of the program.
  int64_t clips = 0;
  if (named && !builder.isPrototype() && reader.has("clipsToBounds")) {
    const bool on = reader.flag("clipsToBounds", false);
    clips = on ? 1 : 2;
    if (on)
      object.setBoolean("NSViewClipsToBoundsKeyName", true);
  }
  fillGuides(reader, object, builder);
  object.setInteger("IBNSClipsToBounds", clips);
}

} // unnamed namespace

const char *const StackViewAreas[3] = {"beginningViews", "middleViews",
                                       "endViews"};

bool isViewList(const document::Node &list) {
  const document::Node *owner = list.getParent();
  const nib::Element *element =
      owner ? nib::findElement(Elements, ElementCount, owner->getName())
            : nullptr;
  return element && nib::hasSubviewList(*element, list.getName());
}

std::vector<const document::Node *> getViewsBelow(const document::Node &node) {
  std::vector<const document::Node *> views;
  for (const document::Node *child : node.getChildren()) {
    if (isViewList(*child))
      views.insert(views.end(), child->getChildren().begin(),
                   child->getChildren().end());
    else if (node.getName() == "tabView" &&
             child->getName() == "tabViewItems") {
      for (const document::Node *item : child->getChildren())
        for (const document::Node *view : item->getChildren())
          if (getViewAbove(*view) == &node)
            views.push_back(view);
    } else if (getViewAbove(*child) == &node)
      views.push_back(child);
  }
  return views;
}

std::vector<const document::Node *> getSubviews(const document::Node &node) {
  std::vector<const document::Node *> views = getViewsBelow(node);
  if (node.getName() != "tabView")
    return views;
  // Of the views of the items, only the one of the selected item: that of
  // "initialItem", else the first one.
  std::string initial;
  for (const auto &attribute : node.getAttributes())
    if (attribute.first == "initialItem")
      initial = attribute.second;
  const document::Node *selected = nullptr;
  for (const document::Node *view : views) {
    const document::Node *item = view->getParent();
    if (item->getName() == "tabViewItem" &&
        (!selected || item->getID() == initial))
      selected = view;
  }
  views.clear();
  if (selected)
    views.push_back(selected);
  return views;
}

const document::Node *getViewAbove(const document::Node &node) {
  const document::Node *parent = node.getParent();
  if (!parent)
    return nullptr;
  if (isViewList(*parent))
    return parent->getParent();
  const std::string &key = node.getKey();
  // The view of an item of a tab view is in the tab view, selected or not.
  if (parent->getName() == "tabViewItem" && key == "view" &&
      parent->getParent() &&
      parent->getParent()->getName() == "tabViewItems")
    return parent->getParent()->getParent();
  if ((parent->getName() == "box" && key == "contentView") ||
      (parent->getName() == "scrollView" &&
       (key == "contentView" || key == "horizontalScroller" ||
        key == "verticalScroller")))
    return parent;
  return nullptr;
}

uint32_t readAutoresizingMask(document::Reader &reader, nib::Builder &builder,
                              bool &given) {
  const document::Node *node =
      reader.child("autoresizingMask", "autoresizingMask");
  given = node != nullptr;
  if (!node)
    return 0;
  document::Reader mask(*node, builder.getPass().problems);
  return shared::readAutoresizingBits(mask);
}

bool readDimensions(document::Reader &size, double &width, double &height) {
  const bool complete = size.has("width") && size.has("height");
  width = size.number("width", 0);
  height = size.number("height", 0);
  return complete;
}

bool isTranslated(const document::Node &view) {
  for (const auto &attribute : view.getAttributes())
    if (attribute.first == "translatesAutoresizingMaskIntoConstraints")
      return attribute.second != "NO";
  return true;
}

uint32_t readFocusRing(document::Reader &reader) {
  const document::Choice types[] = {{"none", 1}, {nullptr, 0}};
  return reader.choice("focusRingType", types, 0) ? NoFocusRing : 0;
}

std::string formatSize(double width, double height) {
  return "{" + shared::formatNumber(width) + ", " +
         shared::formatNumber(height) + "}";
}

bool isKeptRect(const nib::Rect &rect) {
  const double size = 10000, position = 16777217;
  return rect.width <= size && rect.height <= size &&
         std::fabs(rect.x) <= position && std::fabs(rect.y) <= position;
}

std::string formatRect(const nib::Rect &rect) {
  return "{" + formatSize(rect.x, rect.y) + ", " +
         formatSize(rect.width, rect.height) + "}";
}

void fillViewKeys(document::Reader &reader, resources::Object &object,
                  const ViewClass &view, nib::Builder &builder) {
  fillViewBase(reader, object, view, builder);
  addSubviews(reader, object, view.emptySubviews, /*reverse=*/false,
              builder);
}

void fillView(document::Reader &reader, resources::Object &object,
              nib::Builder &builder) {
  const ViewClass view = {readFocusRing(reader), 250, 250, false};
  fillViewKeys(reader, object, view, builder);
}

// In a "direct" document the NIB makes the view of a <customView> itself;
// otherwise it is an NSCustomView, which makes it when the NIB is loaded.
resources::Object *createCustomView(document::Reader &reader,
                                    const nib::Element &,
                                    nib::Builder &builder) {
  if (builder.getPass().head.direct)
    return nib::makeSwapper(reader, builder, nib::readClass(reader),
                            "NSView");
  return builder.getGraph().make("NSCustomView", "NSCustomView");
}

void fillCustomView(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder) {
  const ViewClass view = {readFocusRing(reader), 250, 250, false};
  if (builder.getPass().head.direct) {
    fillViewKeys(reader, object, view, builder);
    return;
  }
  const nib::ClassAttributes attributes = nib::readClass(reader);
  nib::checkCustomClass(reader, attributes, nullptr);
  std::string name = "NSView";
  if (!attributes.name.empty()) {
    name = target::getCustomClass(attributes.name, attributes.module,
                                  attributes.targetProvider,
                                  builder.getPass().target)
               .name;
    object.setObject("IBClassReference",
                     nib::makeClassReference(builder, attributes));
  }
  object.setObject("NSClassName",
                   builder.getGraph().text("NSString", name));
  fillViewBase(reader, object, view, builder);
  // Apple's ibtool has the subviews of an NSCustomView from the last to the
  // first.
  addSubviews(reader, object, view.emptySubviews, /*reverse=*/true, builder);
}

} // namespace appkit
