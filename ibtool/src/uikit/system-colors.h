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

#ifndef OSXCROSS_IBTOOL_UIKIT_SYSTEM_COLORS_H
#define OSXCROSS_IBTOOL_UIKIT_SYSTEM_COLORS_H

#include <string>

namespace uikit {

// The system colors with the values that Apple's ibtool 27.3 writes at 12.0 to
// 26.0. They are not the values of the resources of the document, which do not
// change the NIB.
struct SystemColor {
  const char *name;
  bool gray;
  double red, green, blue; // a gray only has 'red'
  double alpha;
  // Only measured with the legacy attributes, or also as systemColor.
  bool cocoaTouchOnly;
};

// Null for a name that is not in the table.
const SystemColor *findSystemColor(const std::string &name);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_SYSTEM_COLORS_H
