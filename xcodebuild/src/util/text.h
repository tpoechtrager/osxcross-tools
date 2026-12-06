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

#ifndef OSXCROSS_XCODEBUILD_UTIL_TEXT_H
#define OSXCROSS_XCODEBUILD_UTIL_TEXT_H

// Text encodings: UTF-8 and base64 (RFC 4648, section 4).

#include <string>

namespace util {

// Appends the Unicode code point to out, encoded as UTF-8.
void appendUTF8(std::string &out, unsigned code);

// Base64 without line breaks.
std::string encodeBase64(const std::string &data);

// The bytes that base64 text stands for; whitespace is ignored. False if
// the text has other characters, data after the '=' padding, or a length
// that does not fit: groups of four characters, where the last group may
// lack its '=' padding but must have at least two data characters. The
// bytes are appended to out.
bool decodeBase64(const std::string &text, std::string &out);

} // namespace util

#endif // OSXCROSS_XCODEBUILD_UTIL_TEXT_H
