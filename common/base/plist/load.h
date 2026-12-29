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

#ifndef OSXCROSS_COMMON_BASE_PLIST_LOAD_H
#define OSXCROSS_COMMON_BASE_PLIST_LOAD_H

// Reads a file the way Apple's plutil and PlistBuddy do: the format is found
// from the text, and everything that CoreFoundation reads is accepted.
// plist::parse() (plist.h) is stricter.

#include <string>

#include "common/base/plist/plist.h"

namespace plist {

enum Format { BINARY_FORMAT, XML_FORMAT, OPENSTEP_FORMAT };

struct Loaded {
  Loaded() : format(XML_FORMAT), hasSet(false) {}

  Value value;
  Format format;     // of the input
  bool hasSet;       // a binary list with a set, which value has as an array
  std::string error; // why the input could not be read, with a line if known
};

// Binary (bplist00), XML, OpenStep and .strings input. XML may be UTF-8, have
// a UTF-16 byte order mark or declare ISO-8859-1; the other text formats are
// UTF-8 or UTF-16 with a byte order mark. Keys of a dictionary are unique in
// the result: a binary list keeps the first value of a repeated key, the text
// formats the last one, in the place of the first. An empty input is an error,
// white space alone an empty dictionary.
bool load(const std::string &data, Loaded &loaded);

} // namespace plist

#endif // OSXCROSS_COMMON_BASE_PLIST_LOAD_H
