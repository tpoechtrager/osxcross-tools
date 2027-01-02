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

#include "uikit/labels.h"

#include <cmath>
#include <limits>

#include "nib/localized-text.h"
#include "uikit/attributed-text.h"
#include "uikit/colors.h"
#include "uikit/fonts.h"
#include "uikit/text-input.h"
#include "uikit/views.h"

namespace uikit {

namespace {

const document::Choice LineBreaks[] = {
    {"wordWrap", 0},       {"characterWrap", 1},
    {"clip", 2},           {"headTruncation", 3},
    {"tailTruncation", 4}, {"middleTruncation", 5},
    {nullptr, 0}};

const document::Choice Baselines[] = {
    {"alignBaselines", -1}, {"alignCenters", 1}, {"none", 2}, {nullptr, 0}};

void setText(document::Reader &reader, resources::Object &label,
             nib::Builder &builder) {
  if (!reader.has("text") && !reader.child("string", "text")) {
    label.setObject("UIText", nullptr);
    return;
  }
  label.setObject("UIText",
                  nib::makeLocalizedText(builder, reader.getNode(), "text",
                                         reader.string("text", "")));
}

// Whether a float takes the value: the graph cannot see that one was too large
// for the conversion.
bool fitsFloat(double value) {
  return std::fabs(value) <= std::numeric_limits<float>::max();
}

// The smallest size or factor to which the text shrinks. Each gives the
// other with the size of the font. Nothing is written for a text that does not
// shrink.
void setMinimum(document::Reader &reader, resources::Object &label,
                bool shrinks, double fontSize) {
  const bool hasFactor = reader.has("minimumScaleFactor");
  const bool hasSize = reader.has("minimumFontSize");
  if (!shrinks) {
    reader.number("minimumScaleFactor", 0);
    reader.number("minimumFontSize", 0);
    return;
  }
  if (!hasFactor && !hasSize)
    return;
  const char *attribute = hasFactor ? "minimumScaleFactor" : "minimumFontSize";
  const double value = reader.number(attribute, 0);
  if ((hasFactor && hasSize) || fontSize == 0 || !(value > 0) ||
      !fitsFloat(value)) {
    reader.refuse(attribute);
    return;
  }
  double factor = value, size = value;
  if (hasFactor) {
    // The size is rounded to a quarter of a point; which way at exactly
    // half of one is not measured.
    const double quarters = static_cast<float>(value) * fontSize * 4;
    if (std::fabs(quarters - std::floor(quarters) - 0.5) < 1e-4)
      reader.refuse(attribute);
    size = std::floor(quarters + 0.5) / 4;
  } else {
    factor = value / fontSize;
  }
  if (!fitsFloat(size) || !fitsFloat(factor)) {
    reader.refuse(attribute);
    return;
  }
  label.setNumber("UIMinimumFontSize", static_cast<float>(size));
  label.setNumber("UIMinimumScaleFactor", static_cast<float>(factor));
}

bool isNil(document::Reader &reader, const char *key, nib::Builder &builder) {
  const document::Node *node = reader.child("nil", key);
  if (node)
    document::Reader(*node, builder.getPass().problems);
  return node != nullptr;
}

// The color of the key, or null without the element.
resources::Object *readColor(document::Reader &reader, const char *key,
                             nib::Builder &builder) {
  const document::Node *node = reader.child("color", key);
  return node ? makeForegroundColor(*node, builder) : nullptr;
}

// 'attributed' is the color of the attributed text, or null.
void setColors(document::Reader &reader, resources::Object &label,
               const AttributedText *attributed, nib::Builder &builder) {
  // A <nil> says that the label has the usual color, which follows the
  // appearance. Without it, the color stays.
  const bool usual = isNil(reader, "textColor", builder);
  resources::Object *color =
      usual ? nullptr : readColor(reader, "textColor", builder);
  if (attributed)
    color = attributed->color;
  label.setObject("UITextColor",
                  color ? color : makeSystemColor("labelColor", builder));
  label.setBoolean("UIDisableUpdateTextColorOnTraitCollectionChange",
                   !usual && !attributed);

  if (isNil(reader, "highlightedColor", builder))
    return;
  color = readColor(reader, "highlightedColor", builder);
  label.setObject("UIHighlightedColor",
                  color ? color : makeGrayColor("blackColor", 0, 1, builder));
}

} // unnamed namespace

int64_t setLineBreakMode(document::Reader &reader, resources::Object &object,
                         int64_t usual) {
  const int64_t mode = reader.choice("lineBreakMode", LineBreaks, usual);
  if (mode != usual)
    object.setInteger("UILineBreakMode", mode);
  return mode;
}

void setShadowOffset(document::Reader &reader, resources::Object &object,
                     const char *key, const char *archiveKey,
                     double missingHeight, nib::Builder &builder) {
  double width = 0, height = missingHeight;
  if (const document::Node *node = reader.child("size", key)) {
    document::Reader size(*node, builder.getPass().problems);
    width = size.number("width", 0);
    height = size.number("height", 0);
  }
  if (width != 0 || height != 0)
    object.setData(archiveKey, packDoubles({width, height}));
}

void fillLabel(document::Reader &reader, resources::Object &object,
               nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  if (!setViewValues(reader, object, builder, Usual()))
    return;

  const bool attributed = reader.yes("usesAttributedText");
  AttributedText text;
  Font font = makeFont(reader, "fontDescription", LabelFontSize, builder);
  int64_t alignment = readTextAlignment(reader);
  const int64_t lineBreak =
      setLineBreakMode(reader, object, /*usual=*/4); // tailTruncation
  if (attributed) {
    // Its text, font, colors and alignment are those of the attributed
    // string; what the label has of these changes nothing.
    reader.string("text", "");
    if (!makeLabelText(reader, lineBreak, builder, text))
      reader.refuse("usesAttributedText");
    if (reader.child("size", "shadowOffset") || reader.has("enabled"))
      reader.refuseElement("with attributed text has a shadow offset or "
                           "enabled, which is not supported");
    object.setObject("UIText", text.string);
    object.setObject("UIAttributedText", text.attributed);
    font = text.font
               ? Font{text.font, text.fontSize}
               : Font{makeEmptyTextFont(LabelFontSize, builder),
                      LabelFontSize};
    alignment = text.alignment;
  } else {
    setText(reader, object, builder);
  }
  object.setObject("UIFont", font.object);
  setColors(reader, object, attributed ? &text : nullptr, builder);
  setShadowOffset(reader, object, "shadowOffset", "UIShadowOffset", -1,
                  builder);
  object.setInteger("UITextAlignment", alignment);
  const int64_t lines = reader.integer("numberOfLines", 1);
  if (lines < 0)
    reader.refuse("numberOfLines");
  else if (lines != 1)
    object.setInteger("UINumberOfLines", lines);
  const int64_t baseline = reader.choice("baselineAdjustment", Baselines, 1);
  if (baseline >= 0)
    object.setInteger("UIBaselineAdjustment", baseline);
  const bool shrinks = reader.flag("adjustsFontSizeToFit", true);
  if (shrinks)
    object.setBoolean("UIAdjustsFontSizeToFit", true);
  setMinimum(reader, object, shrinks, font.shrinkSize);
  if (reader.yes("adjustsFontForContentSizeCategory"))
    object.setBoolean("UIAdjustsFontForContentSizeCategory", true);
  if (reader.flag("showsExpansionTextWhenTruncated", false))
    object.setBoolean("UIShowsExpansionTextWhenTruncated", true);
  if (reader.yes("adjustsLetterSpacingToFitWidth"))
    object.setBoolean("UIAdjustsLetterSpacingToFit", true);
  if (reader.has("preferredMaxLayoutWidth")) {
    const double width = reader.number("preferredMaxLayoutWidth", 0);
    if (!(width > 0) || !fitsFloat(width))
      reader.refuse("preferredMaxLayoutWidth");
    else
      object.setNumber("UIPreferredMaxLayoutWidth", static_cast<float>(width));
  }
  setOwnConstraints(node, object, builder);
}

} // namespace uikit
