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

#include "uikit/bars.h"

#include "document/reader.h"
#include "shared/values.h"
#include "uikit/colors.h"
#include "uikit/views.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

// Of a bar, whatever the frame of the document says.
const double BarHeight = 54;

const document::Choice BarStyles[] = {
    {"default", 0}, {"black", 1}, {nullptr, 0}};

const document::Choice Positionings[] = {{"fill", 1}, {nullptr, 0}};

void setColor(document::Reader &reader, resources::Object &object,
              const char *childKey, const char *key, nib::Builder &builder) {
  if (const document::Node *color = reader.child("color", childKey))
    object.setObject(key, makeForegroundColor(*color, builder));
}

// Of a bar of a navigation controller, which has the tintColor of the document
// unless it has its own. Nothing is written for the inherited one.
void setTint(document::Reader &reader, resources::Object &object,
             nib::Builder &builder) {
  const document::Node *node = reader.child("color", "tintColor");
  if (!node)
    node = getDocumentTint(builder.getPass());
  if (!node)
    return;
  resources::Object *color = makeForegroundColor(*node, builder);
  if (!isInheritedTint(*node))
    object.setObject("UITintColor", color);
}

// An empty appearance and the three layouts of its items.
resources::Object *makeAppearance(resources::Graph &graph) {
  resources::Object *appearance =
      graph.make("UITabBarAppearance", "UITabBarAppearance");
  appearance->setInteger("Idiom", 1);
  appearance->setInteger("Background.Style", 1);
  const char *const layouts[] = {"Stacked", "Inline", "CompactInline"};
  for (int i = 0; i < 3; ++i) {
    resources::Object *item =
        graph.make("UITabBarItemAppearance", "UITabBarItemAppearance");
    item->setInteger("DefaultStyle", i);
    appearance->setObject(layouts[i], item);
  }
  return appearance;
}

// <tabBarAppearance>, of which only an empty one is supported. Apple's ibtool
// lists a second copy of each in UINibObjectsKey.
void setAppearances(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder) {
  const char *const appearances[][2] = {
      {"standardAppearance", "UITabBarStandardAppearance"},
      {"scrollEdgeAppearance", "UITabBarScrollEdgeAppearance"}};
  for (const auto &appearance : appearances) {
    const document::Node *node =
        reader.child("tabBarAppearance", appearance[0]);
    if (!node)
      continue;
    document::Reader empty(*node, builder.getPass().problems);
    // Apple's ibtool fails with one for an older system.
    if (builder.getPass().target.deployment < target::Version(13, 0))
      empty.refuseElement("needs iOS 13.0");
    resources::Graph &graph = builder.getGraph();
    object.setObject(appearance[1], makeAppearance(graph));
    getNote(reader.getNode(), builder)
        .references.push_back(makeAppearance(graph));
  }
}

void setNavigationValues(document::Reader &reader, resources::Object &object,
                         nib::Builder &builder) {
  if (reader.flag("largeTitles", false))
    object.setBoolean("UIBarPrefersLargeTitles", true);
  if (reader.flag("preservesSuperviewLayoutMargins", false)) {
    object.setBoolean("UIViewPreservesSuperviewMargins", true);
    object.setInteger("UIViewPreservesSpecificSuperviewMargins", 15);
  }
  if (reader.flag("hidden", false))
    object.setBoolean("UIHidden", true);
  if (reader.flag("clipsSubviews", false))
    object.setBoolean("UIClipsToBounds", true);
  const double alpha = reader.number("alpha", 1);
  if (!(alpha >= 0 && alpha <= 1))
    reader.refuse("alpha");
  else if (alpha != 1)
    object.setNumber("UIAlpha", static_cast<float>(alpha));
  if (const int64_t tag = reader.integer("tag", 0))
    object.setInteger("UITag", tag);
  setTint(reader, object, builder);
}

void setTabValues(document::Reader &reader, resources::Object &object,
                  nib::Builder &builder) {
  if (reader.has("itemPositioning"))
    object.setInteger("UITabBarItemPositioning",
                      reader.choice("itemPositioning", Positionings, 1));
  setColor(reader, object, "selectedImageTintColor",
           "UISelectedImageTintColor", builder);
  setAppearances(reader, object, builder);
}

} // unnamed namespace

void fillBar(document::Reader &reader, resources::Object &object,
             nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  if (!reader.requireID())
    return;
  const bool tabs = reader.getNode().getName() == "tabBar";
  if (reader.has("contentMode"))
    reader.expect("contentMode", "scaleToFill");
  double x = 0, y = 0;
  if (const document::Node *node = reader.child("rect", "frame")) {
    document::Reader rect(*node, builder.getPass().problems);
    x = rect.number("x", 0);
    y = rect.number("y", 0);
    rect.number("width", 0);
    rect.number("height", 0);
  }
  // Of the frame, only the origin counts: the bar is archived with width 0
  // and a fixed height, and its autoresizing mask gives it the width.
  if (const document::Node *mask =
          reader.child("autoresizingMask", "autoresizingMask")) {
    document::Reader flags(*mask, builder.getPass().problems);
    shared::readAutoresizingBits(flags);
  }

  object.setData("UIBounds", packDoubles({0, 0, 0, BarHeight}));
  object.setData("UICenter", packDoubles({x, y + BarHeight / 2}));
  setColor(reader, object, "backgroundColor", "UIBackgroundColor", builder);
  object.setBoolean("UIDeepDrawRect", true);
  const bool translucent = reader.flag("translucent", true);
  if (tabs || !translucent)
    object.setBoolean("UIOpaque", true);
  object.setBoolean("UIAutoresizeSubviews", true);
  object.setInteger("UIAutoresizingMask", tabs ? 10 : 2);
  object.setObject("UIViewContentHuggingPriority",
                   graph.text("NSString", "{250, 250}"));
  if (!reader.flag("userInteractionEnabled", true))
    object.setBoolean("UIUserInteractionDisabled", true);
  if (!tabs) {
    object.setData("UIViewLayoutMargins", packDoubles({0, 0, 0, 0}));
    object.setBoolean("UIViewLayoutMarginsAreDirectional", true);
    object.setBoolean("UIIsLocked", true);
    object.setInteger("UIBarPosition", 2);
  }
  if (!reader.flag("insetsLayoutMarginsFromSafeArea", true))
    object.setInteger("UIViewInsetsLayoutMarginsFromSafeArea", 0);
  setClosing(object);
  setColor(reader, object, "barTintColor", "UIBarTintColor", builder);
  if (tabs)
    setTabValues(reader, object, builder);
  else
    setNavigationValues(reader, object, builder);
  object.setInteger("UIBarTranslucence", translucent ? 1 : 2);
  if (reader.choice("barStyle", BarStyles, 0))
    object.setInteger("UIBarStyle", 1);
  // The safe area of a navigation bar is listed like that of a label.
  if (tabs)
    return;
  if (const document::Node *guide = document::findChild(
          reader.getNode(), "viewLayoutGuide", "safeArea")) {
    // The guide is not in the NIB, but without this call the guide of the bar
    // of a navigation controller is refused as left out.
    builder.compile(*guide);
    if (reader.child("constraints", ""))
      reader.refuseElement("with constraints is not supported");
    setOwnConstraints(reader.getNode(), object, builder);
  }
}

void fillToolbar(document::Reader &reader, resources::Object &object,
                 nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  if (!reader.requireID())
    return;
  if (reader.has("contentMode"))
    reader.expect("contentMode", "scaleToFill");
  double x = 0, y = 0, width = 1000;
  if (const document::Node *node = reader.child("rect", "frame")) {
    document::Reader rect(*node, builder.getPass().problems);
    x = rect.number("x", 0);
    y = rect.number("y", 0);
    width = rect.number("width", 0);
    if (!(width >= 0))
      rect.refuse("width");
    rect.number("height", 0);
  }
  // Without the element the mask is that of a view without one. An empty one
  // stands for the mask of a toolbar.
  uint32_t resizing = 36;
  if (const document::Node *mask =
          reader.child("autoresizingMask", "autoresizingMask")) {
    document::Reader flags(*mask, builder.getPass().problems);
    resizing = shared::readAutoresizingBits(flags);
    if (!resizing)
      resizing = 10;
  }

  object.setData("UIBounds", packDoubles({0, 0, width, BarHeight}));
  object.setData("UICenter",
                 packDoubles({x + width / 2, y + BarHeight / 2}));
  setColor(reader, object, "backgroundColor", "UIBackgroundColor", builder);
  object.setBoolean("UIDeepDrawRect", true);
  const bool opaque = reader.flag("opaque", true);
  const bool translucent = reader.flag("translucent", true);
  if (!translucent && !opaque)
    reader.refuse("opaque");
  if (opaque)
    object.setBoolean("UIOpaque", true);
  if (reader.flag("hidden", false))
    object.setBoolean("UIHidden", true);
  if (const int64_t tag = reader.integer("tag", 0))
    object.setInteger("UITag", tag);
  if (!reader.flag("userInteractionEnabled", true))
    object.setBoolean("UIUserInteractionDisabled", true);
  object.setBoolean("UIAutoresizeSubviews", true);
  object.setInteger("UIAutoresizingMask", resizing);
  const double alpha = reader.number("alpha", 1);
  if (!(alpha >= 0 && alpha <= 1))
    reader.refuse("alpha");
  else if (alpha != 1)
    object.setNumber("UIAlpha", static_cast<float>(alpha));
  if (!reader.flag("clearsContextBeforeDrawing", true))
    object.setBoolean("UIClearsContextBeforeDrawing", false);
  setTint(reader, object, builder);
  object.setObject("UIViewContentHuggingPriority",
                   graph.text("NSString", "{250, 250}"));
  setClosing(object);
  if (reader.choice("barStyle", BarStyles, 0))
    object.setInteger("UIBarStyle", 1);
  setColor(reader, object, "barTintColor", "UIBarTintColor", builder);
  // The empty lists of the top object are this one, too.
  resources::Object *&none = builder.getNamed(EmptyListName);
  if (!none)
    none = graph.list("NSArray");
  object.setObject("UIItems", none);
  object.setInteger("UIBarPosition", 1);
  object.setInteger("UIBarTranslucence", translucent ? 1 : 2);
}

} // namespace uikit
