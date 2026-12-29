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

#ifndef OSXCROSS_COMMON_BASE_JSON_JSON_H
#define OSXCROSS_COMMON_BASE_JSON_JSON_H

// A JSON reader (RFC 8259) for files such as SDKSettings.json, which comes
// from the OSXCross compiler wrapper (wrapper/src/tools/json.h), and JSON
// output of property lists. write() without options has the layout of Apple's
// xcodebuild (-list -json, -showBuildSettings -json):
//
//   {
//     "project" : {
//       "configurations" : [
//         "Debug",
//         "Release"
//       ],
//       "name" : "tool"
//     }
//   }
//
// Two spaces per level, " : " between a key and its value, keys sorted by
// compareKeys(), "/" not escaped, and a line break at the end.
// WriteOptions selects what other output needs, such as that of plutil.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/base/plist/plist.h"

namespace json {

// A JSON value. Objects and arrays own their children.
struct Value {
  enum Type { NONE, STRING, NUMBER, BOOLEAN, OBJECT, ARRAY };

  Value() : type(NONE), boolean(false) {}

  Type type;                     // NONE: null, or a value that does not exist
  std::string string;            // STRING (UTF-8); NUMBER as written ("1e3")
  bool boolean;                  // BOOLEAN
  std::vector<std::string> keys; // OBJECT: the keys, in file order
  std::vector<Value> values;     // OBJECT: the value of each key;
                                 // ARRAY: the elements

  bool isString() const { return type == STRING; }
  bool isObject() const { return type == OBJECT; }
  bool isArray() const { return type == ARRAY; }

  // The number of members (OBJECT) or elements (ARRAY).
  size_t size() const { return values.size(); }

  // The member with this key (the last one if the key repeats), or the
  // element at this index. A NONE value if there is none, so lookups can be
  // chained: root["SupportedTargets"]["macosx"]["Archs"][0].string
  // (The index is an int, so that [0] is not ambiguous with a null key.)
  const Value &operator[](const char *key) const;
  const Value &operator[](int index) const;
};

// Why parse() failed. The limits are reached before the rest of the text is
// checked.
enum ParseError {
  PARSE_OK,
  PARSE_INVALID,
  PARSE_TOO_MANY_VALUES, // more than maxValues
  PARSE_TOO_DEEP         // more than 64 nested objects or arrays
};

// Parses exactly one JSON value with at most 64 nested objects or arrays.
// Expects UTF-8 without a byte order mark. Unescaped string bytes are copied
// as supplied. Unicode escapes are decoded and unpaired surrogates rejected.
// Returns false and resets value to NONE on a parse error.
//
// A Value needs far more memory than the shortest text of one ("0,"). For a
// text from a stranger, 'maxValues' limits their number, objects and arrays
// included; more are a parse error.
bool parse(const std::string &text, Value &value,
           size_t maxValues = SIZE_MAX, ParseError *error = nullptr);

// The order of the keys in Apple's output: character by character, '_'
// before the other punctuation, that before digits, and digits before
// letters, which compare without regard to case. Keys that are equal in
// this order are sorted by their bytes.
bool compareKeys(const std::string &a, const std::string &b);

struct WriteOptions {
  WriteOptions()
      : readable(true), escapeSlash(false), strict(false),
        lessKey(compareKeys) {}

  bool readable;    // false: no white space, members in their own order
  bool escapeSlash; // "/" as "\/"
  // Fails for data, dates, UIDs, infinity and NaN, which are otherwise
  // written as null or as their text, and writes REAL with "%.17g".
  bool strict;
  // The order of the keys in the readable layout.
  bool (*lessKey)(const std::string &, const std::string &);
};

// Writes dictionaries, arrays, strings, booleans and numbers, without a line
// break at the end. NONE is null. Strings must be UTF-8; control characters
// are written as escapes. Returns false and leaves text unchanged only with
// options.strict.
bool write(const plist::Value &value, const WriteOptions &options,
           std::string &text);

// The readable layout with a line break at the end. INTEGER and REAL are
// written as their text, data, dates and UIDs as null.
std::string write(const plist::Value &value);

// The same without any white space, and with the members of dictionaries in
// their own order, for data that is sent over a network.
std::string writeCompact(const plist::Value &value);

// Writes a value of parse() for people: two spaces per level, ": " after a
// key, and the members in their own order. No line break at the end.
std::string format(const Value &value);

} // namespace json

#endif // OSXCROSS_COMMON_BASE_JSON_JSON_H
