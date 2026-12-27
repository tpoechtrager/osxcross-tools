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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_CAR_CHECK_H
#define OSXCROSS_COMMON_TESTS_HARNESS_CAR_CHECK_H

// Checks a file with scripts/car-check.py, which shares nothing with the
// writers and readers of common. Skips the test if there is no Python.

#include <string>

#include "common/base/util/bytes.h"

namespace harness {

struct CarCheck {
  std::string error;   // empty for a valid file
  std::string listing; // what the script prints
};

CarCheck checkCar(const util::Bytes &file);

// Only the container.
CarCheck checkCarBom(const util::Bytes &file);

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_CAR_CHECK_H
