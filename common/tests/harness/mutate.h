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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_MUTATE_H
#define OSXCROSS_COMMON_TESTS_HARNESS_MUTATE_H

// Random damage for the tests that feed broken input to a parser.

#include <random>

#include "common/base/util/bytes.h"

namespace harness {

// A copy of 'input' with one of: the data cut at a random position, one byte
// inserted, or 1 to 8 bytes replaced. Empty input is returned unchanged.
util::Bytes mutateBytes(const util::Bytes &input, std::mt19937 &random);

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_MUTATE_H
