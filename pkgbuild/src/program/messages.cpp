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
 *  exception for OpenSSL; see pkgbuild/COPYING.                       *
 ***********************************************************************/

#include "program/messages.h"

#include <cctype>

namespace program {

int fail(std::ostream &err, const std::string &message) {
  std::string sentence = message;

  if (!sentence.empty()) {
    sentence[0] = static_cast<char>(
        std::toupper(static_cast<unsigned char>(sentence[0])));

    if (sentence.back() != '.' && sentence.back() != ')')
      sentence += '.';
  }

  err << "pkgbuild: error: " << sentence << "\n";
  return 1;
}

void printWarnings(const package::Tree &tree, std::ostream &err) {
  for (const std::string &warning : tree.warnings)
    err << "pkgbuild: warning: " << warning << "\n";
}

} // namespace program
