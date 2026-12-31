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

#ifndef OSXCROSS_IBTOOL_UIKIT_VISUAL_EFFECTS_H
#define OSXCROSS_IBTOOL_UIKIT_VISUAL_EFFECTS_H

#include "document/reader.h"
#include "nib/builder.h"

namespace uikit {

// Whether 'node' is the content view of a visual effect view.
bool isEffectContent(const document::Node &node);

// The tint color that the effect gives this content view, or null.
resources::Object *getEffectTint(const document::Node &content,
                                 nib::Builder &builder);

// The object of a content view, which has a class of its own.
resources::Object *makeEffectContentView(nib::Builder &builder);

// The fill function of <visualEffectView>.
void fillVisualEffectView(document::Reader &reader, resources::Object &object,
                          nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_VISUAL_EFFECTS_H
