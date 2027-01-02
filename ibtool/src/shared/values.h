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

#ifndef OSXCROSS_IBTOOL_SHARED_VALUES_H
#define OSXCROSS_IBTOOL_SHARED_VALUES_H

// Values that the documents and archives of macOS and iOS write alike.

#include <cstddef>
#include <cstdint>
#include <string>

#include "common/base/util/bytes.h"
#include "document/reader.h"

namespace shared {

// A number as it is in the strings of an archive.
std::string formatNumber(double value);

// The flags of an <autoresizingMask> as the bits of NSvFlags and
// UIViewAutoresizing, which are the same.
uint32_t readAutoresizingBits(document::Reader &mask);

// Adds a number as NSAttributeInfo has it: seven bits in each byte, the
// lowest first.
void appendNumber(util::Bytes &bytes, size_t number);

} // namespace shared

#endif // OSXCROSS_IBTOOL_SHARED_VALUES_H
