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
 *  exception for OpenSSL; see productbuild/COPYING.                   *
 ***********************************************************************/

#include "program/messages.h"

#include "common/base/util/text.h"

namespace program {

int fail(std::ostream &err, const std::string &message) {
  err << "productbuild: error: " << util::toSentence(message) << "\n";
  return 1;
}

void warn(std::ostream &err, const std::string &message) {
  err << "productbuild: warning: " << message << "\n";
}

} // namespace program
