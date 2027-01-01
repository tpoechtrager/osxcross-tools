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

#ifndef OSXCROSS_IBTOOL_APPKIT_ATTRIBUTED_TEXT_H
#define OSXCROSS_IBTOOL_APPKIT_ATTRIBUTED_TEXT_H

// The text of a text view.

#include <string>

#include "nib/builder.h"

namespace appkit {

struct StoredText {
  std::string text; // empty without an attributed string
  bool helvetica;   // all of it is Helvetica of size 12
};

// Gives the NSTextStorage of a text view its string and, from the
// <attributedString key="textStorage"> of the view, its attributes.
StoredText fillTextStorage(document::Reader &textView,
                           resources::Object &storage, nib::Builder &builder);

// Whether a text view of this size surely holds the text. Apple's ibtool makes
// one that is vertically resizable as high as its text, which would need a
// layout. Only for text in Helvetica of size 12.
bool surelyFits(const StoredText &text, double width, double height);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_ATTRIBUTED_TEXT_H
