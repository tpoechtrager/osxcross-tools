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

#include "uikit/controls.h"

#include <cmath>
#include <limits>

#include "uikit/colors.h"
#include "uikit/image-views.h"
#include "uikit/views.h"

namespace uikit {

namespace {

// The values are UIActivityIndicatorViewStyle-Modern; getOldStyle() has the
// other key.
const document::Choice IndicatorStyles[] = {
    {"whiteLarge", 0}, {"white", 1},  {"gray", 2},
    {"medium", 100},   {"large", 101}, {nullptr, 0}};

int64_t getOldStyle(int64_t style) {
  if (style == 100)
    return 1;
  return style == 101 ? 0 : style;
}

const document::Choice Horizontal[] = {
    {"center", 0},  {"left", 1},     {"right", 2}, {"fill", 3},
    {"leading", 4}, {"trailing", 5}, {nullptr, 0}};

const document::Choice Vertical[] = {
    {"center", 0}, {"top", 1}, {"bottom", 2}, {"fill", 3}, {nullptr, 0}};

const document::Choice ProgressStyles[] = {{"default", 0}, {nullptr, 0}};

// A float that is only written if it is not 'usual'.
void setFraction(document::Reader &reader, const char *attribute,
                 const char *key, double usual, resources::Object &object) {
  const double value = reader.number(attribute, usual);
  if (!(std::fabs(value) <= std::numeric_limits<float>::max()))
    reader.refuse(attribute);
  else if (value != usual)
    object.setNumber(key, static_cast<float>(value));
}

void setColor(document::Reader &reader, const char *element, const char *key,
              resources::Object &object, nib::Builder &builder) {
  if (const document::Node *node = reader.child("color", element))
    object.setObject(key, makeForegroundColor(*node, builder));
}

void setImage(document::Reader &reader, const char *attribute, const char *key,
              resources::Object &object, nib::Builder &builder) {
  if (reader.has(attribute))
    if (resources::Object *image = makeImage(reader, attribute, builder))
      object.setObject(key, image);
}

} // unnamed namespace

void setControlStates(document::Reader &reader, resources::Object &control) {
  if (reader.yes("highlighted"))
    control.setBoolean("UIHighlighted", true);
  if (reader.yes("selected"))
    control.setBoolean("UISelected", true);
  if (!reader.flag("enabled", true))
    control.setBoolean("UIDisabled", true);
}

void setAlignment(document::Reader &reader, resources::Object &control) {
  if (const int64_t h =
          reader.choice("contentHorizontalAlignment", Horizontal, 0))
    control.setInteger("UIContentHorizontalAlignment", h);
  if (const int64_t v =
          reader.choice("contentVerticalAlignment", Vertical, 0)) {
    control.setInteger("UIContentVerticalAlignment", v);
    control.setInteger("UIContentVerticalAlignment2", v);
  }
}

void fillActivityIndicator(document::Reader &reader, resources::Object &object,
                           nib::Builder &builder) {
  // Apple's ibtool writes a tint color of the document where the keys of the
  // newer styles cannot have it, and two for those styles.
  if (const document::Node *node = reader.child("color", "tintColor")) {
    document::Reader(*node, builder.getPass().problems)
        .refuseElement("is not supported for this view");
    return;
  }
  const bool hides = reader.flag("hidesWhenStopped", false);
  const bool animating = reader.flag("animating", false);
  Usual usual;
  usual.horizontalHugging = usual.verticalHugging = 750;
  // Apple's ibtool only says that a stopped indicator is hidden if it also
  // hides when it stops.
  usual.writesHidden = hides || animating;
  if (!setViewValues(reader, object, builder, usual))
    return;

  const int64_t style = reader.choice("style", IndicatorStyles, 0);
  object.setInteger("UIActivityIndicatorViewStyle-Modern", style);
  object.setInteger("UIActivityIndicatorViewStyle", getOldStyle(style));
  if (!hides)
    object.setBoolean("UIHidesWhenStopped", false);
  // It is hidden while it is stopped, whatever the document says.
  // With hidden="YES" setViewValues() has said so.
  if (hides && !animating && !reader.flag("hidden", false))
    object.setBoolean("UIHidden", true);
  if (animating)
    object.setBoolean("UIAnimating", true);
  object.setObject("UIColor", nullptr);
  if (style >= 100)
    object.setObject("UITintColor",
                     makeSystemColor("secondaryLabelColor", builder));
  setOwnConstraints(reader.getNode(), object, builder);
}

void fillSwitch(document::Reader &reader, resources::Object &object,
                nib::Builder &builder) {
  Usual usual;
  usual.horizontalHugging = usual.verticalHugging = 750;
  usual.tintKey = "UISwitchTintColor";
  if (!setViewValues(reader, object, builder, usual))
    return;

  setAlignment(reader, object);
  if (reader.flag("enabled", true))
    object.setBoolean("UISwitchEnabled", true);
  else
    object.setBoolean("UIDisabled", true);
  if (reader.flag("on", false))
    object.setBoolean("UISwitchOn", true);
  setColor(reader, "onTintColor", "UISwitchOnTintColor", object, builder);
  setColor(reader, "thumbTintColor", "UISwitchThumbTintColor", object,
           builder);
  setOwnConstraints(reader.getNode(), object, builder);
}

void fillProgressView(document::Reader &reader, resources::Object &object,
                      nib::Builder &builder) {
  Usual usual;
  usual.verticalHugging = 750;
  usual.minimumHeight = 4;
  if (!setViewValues(reader, object, builder, usual))
    return;

  // Apple's ibtool changes the frame of the bar style, too, in another way.
  reader.choice("progressViewStyle", ProgressStyles, 0);
  const double progress = reader.number("progress", 0);
  if (!(progress >= 0 && progress <= 1))
    reader.refuse("progress");
  else if (progress != 0)
    object.setNumber("UIProgress", static_cast<float>(progress));
  setColor(reader, "progressTintColor", "UIProgressProgressTintColor", object,
           builder);
  setColor(reader, "trackTintColor", "UIProgressTrackTintColor", object,
           builder);
  setOwnConstraints(reader.getNode(), object, builder);
}

void fillSlider(document::Reader &reader, resources::Object &object,
                nib::Builder &builder) {
  Usual usual;
  usual.verticalHugging = 750;
  if (!setViewValues(reader, object, builder, usual))
    return;

  setAlignment(reader, object);
  if (!reader.flag("enabled", true))
    object.setBoolean("UIDisabled", true);
  setFraction(reader, "value", "UIValue", 0, object);
  setFraction(reader, "minValue", "UIMinValue", 0, object);
  setFraction(reader, "maxValue", "UIMaxValue", 1, object);
  if (!reader.flag("continuous", true))
    object.setBoolean("UIContinuous", false);
  setImage(reader, "minimumValueImage", "UIMinimumValueImage", object,
           builder);
  setImage(reader, "maximumValueImage", "UIMaximumValueImage", object,
           builder);
  setColor(reader, "minimumTrackTintColor", "UIMinimumTintColor", object,
           builder);
  setColor(reader, "maximumTrackTintColor", "UIMaximumTintColor", object,
           builder);
  setColor(reader, "thumbTintColor", "UIThumbTintColor", object, builder);
  object.setInteger("UIBehavioralStyle", 0);
  setOwnConstraints(reader.getNode(), object, builder);
}

} // namespace uikit
