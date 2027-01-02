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

#ifndef OSXCROSS_IBTOOL_UIKIT_SYMBOL_IMAGES_H
#define OSXCROSS_IBTOOL_UIKIT_SYMBOL_IMAGES_H

// The images of an image view or of a state of a button, which can be symbols
// of the system.

#include "document/reader.h"
#include "nib/builder.h"

namespace uikit {

struct StateImage {
  resources::Object *image; // null: none, or refused
  // The UIImageSymbolConfiguration that the element prefers, or null.
  resources::Object *configuration;
};

// The UIImageSymbolConfiguration of a <preferredSymbolConfiguration>.
resources::Object *makeImageConfiguration(const document::Node &node,
                                          nib::Builder &builder);

// The image of 'reader': the attribute "image", with catalog="system" for a
// symbol, or <imageReference>; and its <preferredSymbolConfiguration>.
StateImage makeStateImage(document::Reader &reader, nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_SYMBOL_IMAGES_H
