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

#ifndef OSXCROSS_IBTOOL_UIKIT_TEXT_INPUT_H
#define OSXCROSS_IBTOOL_UIKIT_TEXT_INPUT_H

// What the views that take text have in common.

#include "document/reader.h"
#include "nib/builder.h"

namespace uikit {

// The textAlignment of a view that has text; 0 is left, without the attribute.
int64_t readTextAlignment(document::Reader &reader);

// <textInputTraits>, or what a view without it has. 'usual' is the
// autocapitalization of the class, which is not written; without the attribute
// it is none. Only a text field takes secureTextEntry.
void setTextInputTraits(document::Reader &reader, resources::Object &view,
                        int64_t usual, bool takesSecure,
                        nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_TEXT_INPUT_H
