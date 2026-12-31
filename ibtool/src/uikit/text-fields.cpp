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

#include "uikit/text-fields.h"

#include <limits>
#include <string>

#include "nib/localized-text.h"
#include "uikit/colors.h"
#include "uikit/controls.h"
#include "uikit/fonts.h"
#include "uikit/text-input.h"
#include "uikit/views.h"

namespace uikit {

namespace {

const document::Choice BorderStyles[] = {{"none", 0},
                                         {"line", 1},
                                         {"bezel", 2},
                                         {"roundedRect", 3},
                                         {nullptr, 0}};

const document::Choice ClearButtonModes[] = {{"never", 0},
                                             {"whileEditing", 1},
                                             {"unlessEditing", 2},
                                             {"always", 3},
                                             {nullptr, 0}};

bool hasString(document::Reader &reader, const char *name) {
  return reader.has(name) || reader.child("string", name);
}

void setTexts(document::Reader &reader, resources::Object &field,
              nib::Builder &builder) {
  // An empty placeholder is written, an empty text is not.
  if (hasString(reader, "placeholder"))
    field.setObject("UIPlaceholder", nib::makeLocalizedText(
                                         builder, reader.getNode(),
                                         "placeholder",
                                         reader.string("placeholder", "")));
  if (!hasString(reader, "text"))
    return;
  const std::string text = reader.string("text", "");
  if (!text.empty())
    field.setObject("UIText", nib::makeLocalizedText(builder, reader.getNode(),
                                                     "text", text));
}

} // unnamed namespace

void fillTextField(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  Usual usual;
  if (!reader.requireID() ||
      !setViewValues(reader, object, builder, usual))
    return;
  setControlStates(reader, object);
  setAlignment(reader, object);

  if (reader.yes("adjustsFontForContentSizeCategory"))
    object.setBoolean("UIAdjustsFontForContentSizeCategory", true);
  object.setObject("UIFont",
                   makeFont(reader, "fontDescription", 12, builder).object);
  setTexts(reader, object, builder);
  object.setInteger("UITextAlignment", readTextAlignment(reader));
  // A <nil> and no color are the color of labels.
  if (const document::Node *node = reader.child("color", "textColor")) {
    object.setObject("UITextColor", makeForegroundColor(*node, builder));
  } else {
    if (const document::Node *none = reader.child("nil", "textColor"))
      document::Reader(*none, builder.getPass().problems);
    object.setObject("UITextColor", makeSystemColor("labelColor", builder));
  }
  if (const int64_t style = reader.choice("borderStyle", BorderStyles, 0)) {
    object.setInteger("UIBorderStyle", style);
    if (style == 3)
      object.setNumber("UIRoundedRectBackgroundCornerRadius", 0.0);
  }
  if (reader.yes("clearsOnBeginEditing"))
    object.setBoolean("UIClearsOnBeginEditing", true);
  // Changes nothing for a text field.
  reader.flag("clearsOnInsertion", false);
  if (reader.flag("adjustsFontSizeToFit", true))
    object.setBoolean("UIAdjustsFontSizeToFit", true);
  const double minimum = reader.number("minimumFontSize", 0);
  // Apple's ibtool leaves out a negative size.
  if (!(minimum >= 0 && minimum <= std::numeric_limits<float>::max()))
    reader.refuse("minimumFontSize");
  else if (minimum != 0)
    object.setNumber("UIMinimumFontSize", static_cast<float>(minimum));
  if (const int64_t mode =
          reader.choice("clearButtonMode", ClearButtonModes, 0))
    object.setInteger("UIClearButtonMode", mode);
  object.setData("UIClearButtonOffset", packDoubles({3, 1}));
  setTextInputTraits(reader, object, /*usual=*/0, /*takesSecure=*/true,
                     builder);
  object.setBoolean("UIDisableTextColorUpdateOnTraitCollectionChange", true);
  setOwnConstraints(reader.getNode(), object, builder);
}

} // namespace uikit
