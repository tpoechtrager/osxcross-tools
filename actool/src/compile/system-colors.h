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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_ACTOOL_COMPILE_SYSTEM_COLORS_H
#define OSXCROSS_ACTOOL_COMPILE_SYSTEM_COLORS_H

#include <string>

#include "common/formats/image/car.h"

namespace compile {

// A system color as actool stores it. Gray colors have two components.
struct SystemColorValue {
  bool known;
  image::CarColorSpace space;
  double components[4];
};

// The appearances that have values of their own.
enum SystemColorVariant {
  VARIANT_ANY,
  VARIANT_DARK,
  VARIANT_HIGH_CONTRAST,
  VARIANT_DARK_HIGH_CONTRAST,
  VARIANT_LIGHT,
  VARIANT_LIGHT_HIGH_CONTRAST
};

// 'mac': the platform that is built; 'macReference': the reference names
// macOS and not iOS. Null for a name that is not known there.
const SystemColorValue *findSystemColor(const std::string &name, bool mac,
                                        bool macReference,
                                        SystemColorVariant variant);

} // namespace compile

#endif // OSXCROSS_ACTOOL_COMPILE_SYSTEM_COLORS_H
