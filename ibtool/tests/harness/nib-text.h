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

#ifndef OSXCROSS_IBTOOL_TESTS_HARNESS_NIB_TEXT_H
#define OSXCROSS_IBTOOL_TESTS_HARNESS_NIB_TEXT_H

// A NIB archive as text, for expected outputs in tests/data/.

#include <string>

#include "common/base/util/bytes.h"

namespace harness {

// One line for each object and value, objects with their numbers. The class
// and key tables do not show. False if the data is no archive.
bool writeText(const util::Bytes &data, std::string &text);

} // namespace harness

#endif // OSXCROSS_IBTOOL_TESTS_HARNESS_NIB_TEXT_H
