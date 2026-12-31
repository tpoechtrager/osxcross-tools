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

#include "uikit/scroll-views.h"

#include <cmath>
#include <limits>

#include "uikit/guides.h"
#include "uikit/views.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

const document::Choice IndicatorStyles[] = {
    {"default", 0}, {"black", 1}, {"white", 2}, {nullptr, 0}};

const document::Choice DismissModes[] = {
    {"none", 0}, {"onDrag", 1}, {"interactive", 2}, {nullptr, 0}};

const document::Choice Insets[] = {{"automatic", 0},
                                   {"scrollableAxes", 1},
                                   {"never", 2},
                                   {"always", 3},
                                   {nullptr, 0}};

void setZoom(document::Reader &reader, const char *attribute, const char *key,
             resources::Object &view) {
  const double scale = reader.number(attribute, 1);
  if (!(scale >= 0 && scale <= std::numeric_limits<float>::max()))
    reader.refuse(attribute);
  else if (scale != 1)
    view.setNumber(key, static_cast<float>(scale));
}

// The guides that the document declares, each listed as one without a view.
// The guide itself is only in the NIB if a constraint is about it.
std::vector<resources::Object *> listGuides(document::Reader &reader,
                                            nib::Builder &builder) {
  // Each key is looked up once: that refuses a second guide of it.
  const document::Node *content =
      reader.child("viewLayoutGuide", "contentLayoutGuide");
  const document::Node *frame =
      reader.child("viewLayoutGuide", "frameLayoutGuide");
  std::vector<resources::Object *> guides;
  for (const document::Node *child : reader.getNode().getChildren()) {
    if (child != content && child != frame)
      continue;
    document::Reader(*child, builder.getPass().problems).requireID();
    resources::Object *empty = makeEmptyGuide(builder);
    getNote(*child, builder).listedAs = empty;
    guides.push_back(empty);
  }
  return guides;
}

} // unnamed namespace

void setScrolling(document::Reader &reader, resources::Object &view,
                  bool writesVerticalIndicator) {
  view.setInteger("UIScrollViewIndicatorInsetAdjustmentBehavior", 1);
  if (const int64_t style = reader.choice("indicatorStyle", IndicatorStyles, 0))
    view.setInteger("UIIndicatorStyle", style);
  if (!reader.flag("bounces", true))
    view.setBoolean("UIBounceEnabled", false);
  if (!reader.flag("showsHorizontalScrollIndicator", true))
    view.setBoolean("UIShowsHorizontalScrollIndicator", false);
  if (!reader.flag("showsVerticalScrollIndicator", true) &&
      writesVerticalIndicator)
    view.setBoolean("UIShowsVerticalScrollIndicator", false);
  if (!reader.flag("scrollEnabled", true))
    view.setBoolean("UIScrollDisabled", true);
  if (!reader.flag("delaysContentTouches", true))
    view.setBoolean("UIDelaysContentTouches", false);
  if (!reader.flag("canCancelContentTouches", true))
    view.setBoolean("UICanCancelContentTouches", false);
  if (reader.yes("pagingEnabled"))
    view.setBoolean("UIPagingEnabled", true);
  if (reader.flag("bouncesZoom", true))
    view.setBoolean("UIBouncesZoom", true);
  if (reader.yes("alwaysBounceVertical"))
    view.setBoolean("UIAlwaysBounceVertical", true);
  if (reader.yes("alwaysBounceHorizontal"))
    view.setBoolean("UIAlwaysBounceHorizontal", true);
  if (reader.yes("directionalLockEnabled"))
    view.setBoolean("UIDirectionalLockEnabled", true);
  setZoom(reader, "minimumZoomScale", "UIMinimumZoomScale", view);
  setZoom(reader, "maximumZoomScale", "UIMaximumZoomScale", view);
  if (const int64_t mode =
          reader.choice("keyboardDismissMode", DismissModes, 0))
    view.setInteger("UIKeyboardDismissMode", mode);
  view.setInteger("UIScrollViewContentInsetAdjustmentBehavior",
                  reader.choice("contentInsetAdjustmentBehavior", Insets, 0));
}

void fillScrollView(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder) {
  if (!setViewValues(reader, object, builder, Usual()))
    return;
  setScrolling(reader, object);

  const Content content = compileContent(reader, builder);
  Additions additions;
  additions.guides = listGuides(reader, builder);
  setContent(reader.getNode(), object, content, additions, builder);
}

} // namespace uikit
