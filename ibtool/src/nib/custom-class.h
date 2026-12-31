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

#ifndef OSXCROSS_IBTOOL_NIB_CUSTOM_CLASS_H
#define OSXCROSS_IBTOOL_NIB_CUSTOM_CLASS_H

// The customClass attributes of an element.

#include <string>

#include "nib/builder.h"

namespace nib {

struct ClassAttributes {
  std::string name, module;
  bool hasModule, targetProvider;
};

ClassAttributes readClass(document::Reader &reader);

// Refuses the class of a view or window if what Apple's tool writes for it is
// not known: an empty name, a module without a class and a class of AppKit
// other than 'allowed' (null for none).
void checkCustomClass(document::Reader &reader,
                      const ClassAttributes &attributes,
                      const char *allowed);

// The "IBClassReference" that names a custom class.
resources::Object *makeClassReference(Builder &builder,
                                      const ClassAttributes &attributes);

// The NSClassSwapper that makes 'name' in place of 'original', of the class
// rules of 'original'.
resources::Object *makeSwapper(document::Reader &reader, Builder &builder,
                               const ClassAttributes &attributes,
                               const char *original);

// 'className', or a class swapper if there is a custom class.
resources::Object *makeSwappable(document::Reader &reader,
                                 const Element &element, Builder &builder);

} // namespace nib

#endif // OSXCROSS_IBTOOL_NIB_CUSTOM_CLASS_H
