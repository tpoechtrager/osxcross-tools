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

#ifndef OSXCROSS_IBTOOL_NIB_PROPERTIES_H
#define OSXCROSS_IBTOOL_NIB_PROPERTIES_H

// Attributes that go into the archive on their own.

#include <cstddef>

#include "nib/builder.h"

namespace nib {

struct Property {
  enum Form {
    FLAG,          // only "YES" is measured: true, else the key is left out
    TEXT,          // a text that is not empty, else the key is left out
    LOCALIZED_TEXT // always written, "" without the attribute
  };

  const char *attribute;
  Form form;
  const char *key;
};

void applyProperties(document::Reader &reader, const Property *properties,
                     size_t count, resources::Object &object,
                     Builder &builder);

} // namespace nib

#endif // OSXCROSS_IBTOOL_NIB_PROPERTIES_H
