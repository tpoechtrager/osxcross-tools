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

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_RESOURCES_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_RESOURCES_H

// The Resources of a product: the files of the resource folder that the
// Distribution names, and the Localizable.strings of its languages.

#include <cstdint>
#include <string>
#include <vector>

namespace package {

struct Resource {
  std::string name; // in the product: "license.txt" or "de.lproj/license.txt"
  std::string path; // the file
  uint64_t device, file; // which file that was, to see a replaced one
};

// The name of a language folder as productbuild writes it, such as
// "de.lproj" for "German.lproj".
std::string getLanguageFolderName(const std::string &name);

// Finds the files that 'references' name, at the top of 'directory' and in
// each of its .lproj folders, and changes each reference to the file name
// alone, which is what the Distribution then says. The resources are sorted
// by their names. A missing file, a path that is absolute or has "..", a link
// that leads out of the folder and two files for one name are errors.
bool findResources(const std::string &directory,
                   std::vector<std::string> &references,
                   std::vector<Resource> &resources, std::string &error);

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_RESOURCES_H
