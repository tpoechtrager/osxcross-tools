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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/


#ifndef PKGUTIL_FILES_ATTRIBUTES_H
#define PKGUTIL_FILES_ATTRIBUTES_H

// Extended attributes of expanded packages, as Apple's pkgutil restores them.

#include <ostream>
#include <string>

#include "common/formats/archive/source.h"
#include "common/formats/archive/xar.h"

namespace files {

// Collects the attributes that the host or the file system did not take, for
// one warning of a command.
class AttributeFailures {
public:
  // The first failure is the one that the warning names.
  void add(const std::string &path, const std::string &name,
           const std::string &reason);

  // Writes "pkgutil: warning: <what>, such as ..." if there was a failure.
  void warn(const std::string &what, std::ostream &err) const;

private:
  std::string example;
};

// Checks the attributes of the table before anything is written: their
// number, names and sizes against limits, and their values against the
// checksums. An attribute that the table describes incompletely or that does
// not match is an error.
bool checkAttributes(const archive::XarReader &reader, std::string &error);

// Sets the attributes that the table has for its entries (<ea>) on what was
// written for them below 'target'.
void restoreAttributes(const archive::XarReader &reader,
                       const std::string &target, AttributeFailures &failures);

// For a directory that was unpacked from a payload: sets the attributes of
// each "._<name>" that is beside <name> on <name> and removes it. A file that
// is not AppleDouble, or whose attributes are not all taken, stays.
void mergeAppleDouble(const std::string &directory,
                      AttributeFailures &failures);

} // namespace files

#endif // PKGUTIL_FILES_ATTRIBUTES_H
