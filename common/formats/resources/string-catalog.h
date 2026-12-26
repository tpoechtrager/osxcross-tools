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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_FORMATS_RESOURCES_STRING_CATALOG_H
#define OSXCROSS_COMMON_FORMATS_RESOURCES_STRING_CATALOG_H

// String catalogs (.xcstrings) and the .strings and .stringsdict files that
// Apple's "xcstringstool compile" (Xcode 27.3) makes from them.

#include <string>
#include <vector>

#include "common/base/plist/plist.h"

namespace resources {

// The tables of one language. The files go to <folder>/<catalog>.strings and
// <catalog>.stringsdict; a table without entries has no file.
struct LanguageTables {
  std::string folder;      // "<language>.lproj"; "base.lproj" for Base
  plist::Value strings;    // DICT of key to text
  plist::Value stringsDict; // DICT of key to plural or device rule
};

// Compiles the JSON text of a string catalog. The tables are sorted by
// language; a language without an entry is left out. A variation that is not
// supported is left out with a warning. Returns false with the message of
// xcstringstool for input that it rejects.
bool compileStringCatalog(const std::string &text,
                          std::vector<LanguageTables> &tables,
                          std::vector<std::string> &warnings,
                          std::string &error);

} // namespace resources

#endif // OSXCROSS_COMMON_FORMATS_RESOURCES_STRING_CATALOG_H
