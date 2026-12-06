/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#ifndef OSXCROSS_XCODEBUILD_UTIL_MD5_H
#define OSXCROSS_XCODEBUILD_UTIL_MD5_H

// MD5 (RFC 1321). Xcode derives the names of DerivedData directories from
// the MD5 of a path; it is not used for anything that needs security.

#include <string>

namespace util {

// The 16 bytes of the digest.
std::string md5(const std::string &data);

} // namespace util

#endif // OSXCROSS_XCODEBUILD_UTIL_MD5_H
