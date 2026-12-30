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

#ifndef OSXCROSS_IBTOOL_TARGET_CLASS_NAMES_H
#define OSXCROSS_IBTOOL_TARGET_CLASS_NAMES_H

// The names of a custom class in the output.

#include <string>

#include "target/target.h"

namespace target {

struct CustomClass {
  std::string name;     // as the runtime knows it: mangled with a module
  std::string plain;    // as the document has it
  std::string module;   // empty: none
  bool targetProvider;  // customModuleProvider="target"
};

// 'module' is the attribute customModule.
CustomClass getCustomClass(const std::string &plain, const std::string &module,
                           bool targetProvider, const Target &target);

} // namespace target

#endif // OSXCROSS_IBTOOL_TARGET_CLASS_NAMES_H
