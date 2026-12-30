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

#ifndef OSXCROSS_COMMON_BASE_UTIL_TEXT_H
#define OSXCROSS_COMMON_BASE_UTIL_TEXT_H

// Text encodings (UTF-8 and base64, RFC 4648, section 4) and the string
// primitives that the formats and the tools share. The primitives work on
// bytes: they do not depend on the locale, and bytes of 0x80 and above are
// never changed or counted as white space.

#include <cstdint>
#include <string>

namespace util {

// True if text begins with prefix. An empty prefix matches every text.
bool startsWith(const std::string &text, const std::string &prefix);

// True if text ends with suffix. An empty suffix matches every text.
bool endsWith(const std::string &text, const std::string &suffix);

// The text without leading and trailing space, tab, CR and LF (not VT or
// FF). Empty if the text is empty or has nothing else.
std::string trimSpace(const std::string &text);

// The text with the control characters (below 0x20 and 0x7f) as \xNN (two
// lower case hexadecimal digits) and the backslash as two backslashes, so
// that it fits on one line and can be read back. Other bytes stay.
std::string escape(const std::string &text);

// The text without leading and trailing space and tab only. A line feed
// stays. Empty if the text is empty or has nothing else.
std::string trimBlanks(const std::string &text);

// The text with the letters A to Z changed to a to z. Other bytes, also
// those of 0x80 and above, are unchanged.
std::string asciiLower(const std::string &text);

// A message as a sentence: the first letter in upper case and a period at the
// end, unless it ends with one or with ")".
std::string toSentence(const std::string &message);

// The number 'text' (digits, a point and digits; one of the two runs of
// digits may be empty) times 'factor', rounded down, without the rounding of
// floating point. UINT64_MAX if it does not fit. False for other text.
// 'factor' must be at most UINT64_MAX / 10.
bool scaleDecimal(const std::string &text, uint64_t factor, uint64_t &result);

// The length of the UTF-8 sequence at 'at', which must be below the size, and
// its code point; 0 for bytes that are none, also for overlong forms,
// surrogates and values above U+10FFFF.
size_t decodeUTF8(const std::string &text, size_t at, uint32_t &code);

// The text with control characters (below 0x20, 0x7f to 0x9f) and bytes that
// are no UTF-8 as \xNN, for text from a file that goes to a terminal. A
// backslash stays.
std::string escapeControls(const std::string &text);

// A text that goes into one line and into XML: controls, also those that
// change the direction of text, and bytes that are no UTF-8 become '?'.
std::string clean(const std::string &text);

// Appends the Unicode code point to out, encoded as UTF-8.
void appendUTF8(std::string &out, unsigned code);

// True if text is UTF-8: no truncated or stray bytes, no overlong forms,
// surrogates or values above U+10FFFF.
bool isUTF8(const std::string &text);

// Base64 without line breaks.
std::string encodeBase64(const std::string &data);

// The bytes that base64 text stands for; whitespace is ignored. False if
// the text has other characters, data after the '=' padding, or a length
// that does not fit: groups of four characters, where the last group may
// lack its '=' padding but must have at least two data characters. The
// bytes are appended to out.
bool decodeBase64(const std::string &text, std::string &out);

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_TEXT_H
