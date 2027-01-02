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

#ifndef OSXCROSS_IBTOOL_UIKIT_ATTRIBUTED_TEXT_H
#define OSXCROSS_IBTOOL_UIKIT_ATTRIBUTED_TEXT_H

// The attributed text of a label and the attributed title of a button state.

#include <cstdint>

#include "nib/builder.h"

namespace uikit {

struct AttributedText {
  resources::Object *string = nullptr;     // the text alone
  resources::Object *attributed = nullptr; // the NS(Mutable)AttributedString
  // The font and color of the first characters, which a label takes for its
  // own; null without one.
  resources::Object *font = nullptr, *color = nullptr;
  double fontSize = 0;   // of 'font', 0 without it
  int64_t alignment = 4; // of UIKit, from the paragraph style; natural
};

// The <attributedString key="attributedText"> of a label with
// 'lineBreakMode' (NSLineBreakMode). False without the element.
bool makeLabelText(document::Reader &reader, int64_t lineBreakMode,
                   nib::Builder &builder, AttributedText &result);

// The <attributedString key="attributedTitle"> of a button state.
bool makeButtonTitle(document::Reader &state, nib::Builder &builder,
                     AttributedText &result);

// The attributes of a title that only has a font, or none for null: equal ones
// of a NIB are one object, those of attributed strings too.
resources::Object *makeTitleAttributes(resources::Object *font,
                                       nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_ATTRIBUTED_TEXT_H
