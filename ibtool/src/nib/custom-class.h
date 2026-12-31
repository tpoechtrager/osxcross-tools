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

// The "IBClassReference" that names a custom class.
resources::Object *makeClassReference(Builder &builder,
                                      const ClassAttributes &attributes);

// The NSClassSwapper that makes 'name' in place of 'original', of the class
// rules of 'original'. A module without a class is a problem.
resources::Object *makeSwapper(document::Reader &reader, Builder &builder,
                               const ClassAttributes &attributes,
                               const char *original);

// 'className', or a class swapper if there is a custom class.
resources::Object *makeSwappable(document::Reader &reader,
                                 const Element &element, Builder &builder);

} // namespace nib

#endif // OSXCROSS_IBTOOL_NIB_CUSTOM_CLASS_H
