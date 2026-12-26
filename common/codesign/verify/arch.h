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

#ifndef OSXCROSS_COMMON_CODESIGN_VERIFY_ARCH_H
#define OSXCROSS_COMMON_CODESIGN_VERIFY_ARCH_H

// The architecture of -a: a name such as "arm64e", or the numbers of the
// CPU type and, after a comma, the CPU subtype, in decimal or after "0x" in
// hexadecimal, as Apple's codesign reads them.

#include <cstddef>
#include <string>
#include <vector>

#include "common/base/macho/file.h"

namespace verify {

// Whether 'architecture' is given as numbers.
bool isNumericArchitecture(const std::string &architecture);

// Whether 'architecture' names one architecture: it is not empty and its
// CPU type is not the number 0.
bool isSingleArchitecture(const std::string &architecture);

// The slices that 'architecture' selects, as indexes in the order of
// macho::getSliceOrder() with the native one first. All of them if it is
// empty or has the CPU type 0; none if the file does not have it.
//
// Numbers select one slice of their CPU type: the one with that subtype,
// else the one with the subtype for all CPUs of the type, else the first.
std::vector<size_t> selectSlices(const macho::Container &container,
                                 const std::string &architecture);

} // namespace verify

#endif // OSXCROSS_COMMON_CODESIGN_VERIFY_ARCH_H
