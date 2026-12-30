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

#ifndef OSXCROSS_IBTOOL_TESTS_HARNESS_NIB_MODEL_H
#define OSXCROSS_IBTOOL_TESTS_HARNESS_NIB_MODEL_H

// NIB archives as the comparison sees them.

#include <string>

#include "common/formats/resources/nib-archive.h"

namespace harness {

bool isNibArchive(const util::Bytes &data);

// Takes the archive apart into a graph and encodes it again. True if that
// gives the same, apart from the order of the class and key tables. 'runtime'
// is the macOS version the NIB is for, "" for 11.0 and later.
bool canRebuild(const util::Bytes &data, const std::string &runtime,
                std::string &error);

// The tolerances of the order of connections and sets. 'storyboard': all
// kinds of connections may be in another order, else only NSNibConnector and
// those of accessibility. False if two connections cannot be told apart.
bool sortConnections(resources::NibArchive &archive, bool storyboard);

// Numbers the objects again, in the order the encoder visits them.
void renumber(resources::NibArchive &archive);

// The object of the UUID of each controller.
std::vector<size_t> findUUIDs(const resources::NibArchive &archive);

// The path of keys from the root to each object.
std::vector<std::string> getPaths(const resources::NibArchive &archive);

} // namespace harness

#endif // OSXCROSS_IBTOOL_TESTS_HARNESS_NIB_MODEL_H
