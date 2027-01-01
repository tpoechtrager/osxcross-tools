/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_TESTS_HARNESS_MODEL_LINES_H
#define OSXCROSS_IBTOOL_TESTS_HARNESS_MODEL_LINES_H

// What the model of a storyboard says about its compiled form, as text that
// tools/storyboard-model.py also makes of Apple's products.

#include <string>
#include <vector>

#include "uikit/storyboard.h"

namespace harness {

// One line for each NIB ("nib <name>") and for each value of Info.plist
// ("info <key> <value>"), sorted.
std::vector<std::string> describeModel(const uikit::Storyboard &storyboard);

} // namespace harness

#endif // OSXCROSS_IBTOOL_TESTS_HARNESS_MODEL_LINES_H
