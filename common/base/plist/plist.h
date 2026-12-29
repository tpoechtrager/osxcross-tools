/***********************************************************************
 *  OSXCross Compiler Wrapper                                          *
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

#ifndef OSXCROSS_COMMON_BASE_PLIST_PLIST_H
#define OSXCROSS_COMMON_BASE_PLIST_PLIST_H

#include <cstddef>
#include <string>
#include <vector>

// Apple's property lists: a reader for XML and the binary format (bplist00),
// and a writer for XML. The reader comes from the OSXCross compiler wrapper
// (wrapper/src/tools/plist.h); its XML level is the scanner of xml/scanner.h.
namespace plist {

// A property list value. Dictionaries and arrays own their children.
struct Value {
  enum Type {
    NONE, STRING, INTEGER, REAL, BOOLEAN, DATE, DATA, ARRAY, DICT, UID
  };

  Value() : type(NONE), boolean(false), seconds(0) {}

  // The members that are smaller than a pointer come first: the reader of
  // the binary format counts sizeof(Value) against its memory budget, so
  // padding between them would make it refuse lists that it reads else.
  Type type;                     // NONE: a value that does not exist
  bool boolean;                  // BOOLEAN
  double seconds;                // DATE of a binary property list: its
                                 // seconds since 2001 with the fraction
  std::string string;            // STRING (UTF-8); INTEGER, REAL and UID as
                                 // text ("42", "10.5"); DATE in ISO 8601
                                 // ("2026-11-19T12:00:00Z"); DATA as the
                                 // raw bytes
  std::vector<std::string> keys; // DICT: the keys, in file order
  std::vector<Value> values;     // DICT: the value of each key;
                                 // ARRAY: the elements

  bool isString() const { return type == STRING; }
  bool isDict() const { return type == DICT; }
  bool isArray() const { return type == ARRAY; }

  // The number of members (DICT) or elements (ARRAY).
  size_t size() const { return values.size(); }

  // The member with this key (the last one if the key repeats), or the
  // element at this index. A NONE value if there is none, so lookups can be
  // chained: root["SupportedTargets"]["macosx"]["Archs"][0].string
  const Value &operator[](const char *key) const;
  const Value &operator[](int index) const;

  // Replaces the member with this key, or adds it at the end.
  void set(const std::string &key, const Value &value);
  // Removes the members with this key.
  void remove(const std::string &key);
  // Adds an element at the end of an array.
  void append(const Value &value);
};

// The formats of property lists, and JSON, which load() reads.
enum Format { BINARY_FORMAT, XML_FORMAT, OPENSTEP_FORMAT, JSON_FORMAT };

Value makeString(const std::string &text);
Value makeInteger(long long number);
Value makeBoolean(bool boolean);
Value makeData(const std::string &bytes);
Value makeArray();
Value makeDict();

// Reads XML property lists and binary property lists in bplist00 format.
// The format is detected from the first bytes. On a parse error, returns
// false and resets value to NONE. Values nested more than 64 levels deep
// are rejected. Binary input is also subject to an expansion budget.
//
// XML input must be UTF-8, with an optional byte order mark; other bytes are
// an error. The characters are otherwise taken as they are, as CoreFoundation
// does: control characters and the UTF-8 forms of U+FFFE and U+FFFF are
// accepted, and CR LF and CR stay in the text. A numeric character reference
// to U+FFFE or U+FFFF is an error, as in XML 1.0.
// The optional <plist> wrapper may have attributes. Value and key elements
// must be attribute-free. Whitespace, comments, processing instructions
// and DOCTYPE declarations are skipped between elements and after the
// root. Text supports CDATA, predefined XML entities and numeric character
// references.
//
// XML integers accept decimal and 0x hexadecimal notation. In both formats
// the supported range is -2^63 through 2^64 - 1. XML data is decoded from
// base64, with whitespace and optional final padding. XML real and date
// values are kept as trimmed text. A real must be nonempty; a date must
// have the form that CoreFoundation reads, "[-]<year>-MM-DDTHH:MM:SSZ"
// with exactly two digits for each field after the year.
//
// Binary input supports null, booleans, integers, reals, dates, data,
// ASCII and UTF-16BE strings, UIDs, arrays, dictionaries and sets.
// Null becomes NONE. Sets and ordered sets become arrays. Newer binary
// versions and OpenStep text property lists are unsupported.
bool parse(const std::string &data, Value &value);

// The two readers of parse() for load() (plist/load.h), which needs more
// than parse() tells.
//
// XML as CoreFoundation reads it: attributes on any element, <key> elements
// outside of dictionaries as strings, anything after the root value, any
// characters in <data>, and "inf" and "nan" spellings in <real>. <integer>,
// <real> and <date> must have no white space around them. 'text' is UTF-8. On
// an error, resets value to NONE and sets error to a text with a line number.
bool parseLenientXML(const std::string &text, Value &value,
                     std::string &error);

// A binary property list; 'hasSet' tells that it holds a set, which the value
// has as an array.
bool parseBinary(const std::string &data, Value &value, bool &hasSet);

// False if a property list in XML_FORMAT or BINARY_FORMAT cannot hold the
// value: a NONE value, in XML a string or key with a NUL, or a number or date
// text that the writers would have to replace. Call it before writing.
bool check(const Value &value, Format format, std::string &error);

// The text of a date as CoreFoundation writes it: February 30 and the like
// carry over to the next month. False for text that is no date.
bool normalizeDate(std::string &text);

// The seconds since 2001-01-01 00:00:00 UTC of a DATE, with the fraction of a
// binary property list. 0 for text that is no date.
double getDateSeconds(const Value &value);

// Writes the value as an XML property list in the layout of Apple's
// CoreFoundation: a tab per level, dictionary keys sorted by their UTF-16
// code units, data as base64 in lines of 76 characters less 8 per level (at
// least 12, with at most 8 tabs), a UID as a dictionary with the key CF$UID,
// and "<dict/>", "<array/>" for empty containers. A NONE value is written as
// an empty string. The real "-0.0" is written as "0.0". Strings must be UTF-8.
std::string writeXML(const Value &value);

// Writes the value as a binary property list (bplist00). Equal keys and
// single values are written once and shared; data, UIDs, arrays and
// dictionaries are not. Dictionary members are in file order, and parse()
// reads it back to the same value. A NONE value is written as null, which
// macOS does not accept in a property list (measured with plutil of
// macOS 27).
// Integers, reals, dates and UIDs are converted from their text; a date
// that parse() would reject is written as 2001-01-01 00:00:00 UTC, an
// integer or UID as 0. A date is written from 'seconds' instead if 'string'
// is still the text of that number.
std::string writeBinary(const Value &value);

} // namespace plist

#endif // OSXCROSS_COMMON_BASE_PLIST_PLIST_H
