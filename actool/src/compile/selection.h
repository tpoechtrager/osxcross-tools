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

#ifndef OSXCROSS_ACTOOL_COMPILE_SELECTION_H
#define OSXCROSS_ACTOOL_COMPILE_SELECTION_H

// Which entries of a set go into the catalog for the platform and the devices
// of a run, and with which attributes. The rules are those of actool of Xcode
// 27.3. Where its result changes from run to run, ours is fixed: an image
// without a direction or a gamut wins.

#include <string>
#include <vector>

#include "compile/context.h"

namespace compile {

struct Choice {
  const resources::CatalogEntry *entry;
  image::CarKey key;
};

// The entries of 'set' that are used. 'omitted' are indexes of entries that
// were left out already. 'images' is true for image sets, which have a file
// each and a scale. Warns about unassigned entries and about a set without
// any.
std::vector<Choice> selectEntries(Context &context,
                                  const resources::CatalogSet &set,
                                  const std::vector<size_t> &omitted,
                                  unsigned unassignedFiles);

} // namespace compile

#endif // OSXCROSS_ACTOOL_COMPILE_SELECTION_H
