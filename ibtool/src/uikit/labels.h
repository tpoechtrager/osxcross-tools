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

#ifndef OSXCROSS_IBTOOL_UIKIT_LABELS_H
#define OSXCROSS_IBTOOL_UIKIT_LABELS_H

// UILabel, and what other views with a text have, too.

#include <cstdint>

#include "nib/builder.h"

namespace uikit {

// The size of the font of a label that names none.
const int LabelFontSize = 17;

// The lineBreakMode of 'reader'. 'usual' is that of the class, which is not
// written, as the missing attribute. Returns the mode.
int64_t setLineBreakMode(document::Reader &reader, resources::Object &object,
                      int64_t usual);

// The <size> of 'reader' with the key 'key', written as 'archiveKey' unless
// both numbers are zero. Without the element, the height is 'missingHeight'.
void setShadowOffset(document::Reader &reader, resources::Object &object,
                     const char *key, const char *archiveKey,
                     double missingHeight, nib::Builder &builder);

// The fill function of <label>.
void fillLabel(document::Reader &reader, resources::Object &object,
               nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_LABELS_H
