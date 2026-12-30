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

#include "target/class-names.h"

namespace target {

CustomClass getCustomClass(const std::string &plain, const std::string &module,
                           bool targetProvider, const Target &target) {
  CustomClass result;
  result.plain = plain;
  // With the provider "target", --module replaces the module of the document.
  result.module = targetProvider && !target.module.empty() ? target.module
                                                           : module;
  result.targetProvider = targetProvider;
  // The mangled name of a Swift class; the lengths count bytes.
  result.name = result.module.empty()
                    ? plain
                    : "_TtC" + std::to_string(result.module.size()) +
                          result.module + std::to_string(plain.size()) + plain;
  return result;
}

} // namespace target
