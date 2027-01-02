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

#ifndef OSXCROSS_IBTOOL_UIKIT_COLORS_H
#define OSXCROSS_IBTOOL_UIKIT_COLORS_H

#include "nib/builder.h"

namespace uikit {

struct Color {
  enum Kind { VALUES, NAMED, SYSTEM };

  Color() : object(nullptr), kind(VALUES) {}

  resources::Object *object; // the UIColor; null if the color is refused
  Kind kind;
};

// What a color is the background of. Apple's ibtool replaces some backgrounds
// of table, collection and text views.
enum class Background {
  VIEW,
  PLAIN_TABLE,
  GROUPED_TABLE,
  INSET_GROUPED_TABLE,
  COLLECTION_VIEW,
  TEXT_VIEW
};

// Whether a <color> names a system color, whose components do not count.
bool isSystemColor(const document::Node &color);

// The UIColor of a <color> element. A named color is taken from the resources
// of the document.
Color makeColor(const document::Node &color, nib::Builder &builder,
                Background background = Background::VIEW);

// The background that is written without a <color>, or null.
resources::Object *makeDefaultBackground(Background background,
                                         nib::Builder &builder);

// The gray of UIKit of this name, such as the color that a label has without
// one of the document.
resources::Object *makeGrayColor(const std::string &name, double white,
                                 double alpha, nib::Builder &builder);

// The object of a <color> whose use before iOS 13.0 was not measured: a named
// one is refused there, as it may need what the view of a controller does for
// its background.
resources::Object *makeForegroundColor(const document::Node &node,
                                       nib::Builder &builder);

// A UIColor of these sRGB values that is not shared with others and has no
// name.
resources::Object *makeOwnColor(double red, double green, double blue,
                                double alpha, nib::Builder &builder);

// The values of a <color> in such a UIColor, with 'tintAlpha' in place of its
// alpha if that is not negative. Null, with a problem, for a named color, and
// without 'tintAlpha' for a black, white or clear gray.
resources::Object *copyColorValues(const document::Node &node,
                                   nib::Builder &builder,
                                   double tintAlpha = -1);

// The color of the catalog "System" of this name, or null for one that was not
// measured.
resources::Object *makeCatalogColor(const std::string &name,
                                    nib::Builder &builder);

// Whether a tintColor is the system color of that name. Apple's ibtool takes a
// view with it for one without a tint color.
bool isInheritedTint(const document::Node &color);

// The color of UIKit of this name, which has to be one of the known ones.
resources::Object *makeSystemColor(const std::string &name,
                                   nib::Builder &builder);

// The tintColor of a storyboard, or null. That of a XIB changes nothing.
const document::Node *getDocumentTint(const nib::Pass &pass);

// The tintColor of the document, if 'view' is the view of a controller that has
// none of its own, otherwise null. Apple's ibtool writes that view as if it had
// it.
const document::Node *getRootTint(const document::Node &view,
                                  const nib::Pass &pass);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_COLORS_H
