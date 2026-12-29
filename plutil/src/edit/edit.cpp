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
 *  exception for OpenSSL; see plutil/COPYING.                         *
 ***********************************************************************/

#include "edit/edit.h"

#include <algorithm>
#include <climits>
#include <cstddef>
#include <iterator>

#include "common/base/plist/convert.h"
#include "common/base/plist/load.h"
#include "common/base/util/text.h"
#include "edit/keypath.h"

namespace edit {

namespace {

// The numbers of -integer and -float are read as far as they look like one,
// as measured: blanks, a sign and digits; anything else is ignored.
size_t skipBlanks(const std::string &text) {
  size_t pos = 0;

  while (pos < text.size() &&
         (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\n' ||
          text[pos] == '\r' || text[pos] == '\f' || text[pos] == '\v'))
    ++pos;

  return pos;
}

bool skipDigits(const std::string &text, size_t &pos) {
  const size_t start = pos;

  while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9')
    ++pos;

  return pos != start;
}

void skipSign(const std::string &text, size_t &pos) {
  if (pos < text.size() && (text[pos] == '+' || text[pos] == '-'))
    ++pos;
}

// Stops at the limits of long long.
long long toInteger(const std::string &text) {
  size_t pos = skipBlanks(text);
  const bool negative = pos < text.size() && text[pos] == '-';
  skipSign(text, pos);
  long long number = 0;

  // Counted below zero, where the range is larger by one.
  for (; pos < text.size() && text[pos] >= '0' && text[pos] <= '9'; ++pos) {
    const int digit = text[pos] - '0';
    number = number < (LLONG_MIN + digit) / 10 ? LLONG_MIN
                                               : number * 10 - digit;
  }

  if (negative)
    return number;

  return number == LLONG_MIN ? LLONG_MAX : -number;
}

// The text of a REAL; no hexadecimal numbers, "inf" or "nan".
std::string toReal(const std::string &text) {
  const size_t start = skipBlanks(text);
  size_t pos = start;
  skipSign(text, pos);
  bool digits = skipDigits(text, pos);

  if (pos < text.size() && text[pos] == '.') {
    ++pos;
    digits = skipDigits(text, pos) || digits;
  }

  if (!digits)
    return "0.0";

  if (pos < text.size() && (text[pos] == 'e' || text[pos] == 'E')) {
    size_t exponent = pos + 1;
    skipSign(text, exponent);

    if (skipDigits(text, exponent))
      pos = exponent;
  }

  return text.substr(start, pos - start);
}

// Characters outside of base64 are ignored, incomplete groups are an error.
bool toData(const std::string &text, std::string &bytes) {
  std::string digits;

  for (const char c : text) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '+' || c == '/' || c == '=')
      digits += c;
  }

  return digits.size() % 4 == 0 && util::decodeBase64(digits, bytes);
}

} // unnamed namespace

bool isValueType(const std::string &type) {
  static const char *const Types[] = {"-bool",  "-integer", "-float",
                                      "-string", "-date",   "-data",
                                      "-xml",    "-json",   "-array",
                                      "-dictionary"};
  return std::find(std::begin(Types), std::end(Types), type) !=
         std::end(Types);
}

bool makeValue(const std::string &type, const std::string &text,
               plist::Value &value, std::string &error) {
  value = plist::Value();

  if (type == "-bool") {
    value = plist::makeBoolean(text == "YES" || text == "yes" ||
                               text == "TRUE" || text == "true");
  } else if (type == "-integer") {
    value = plist::makeInteger(toInteger(text));
  } else if (type == "-float") {
    value.type = plist::Value::REAL;
    value.string = toReal(text);
    plist::canonicalize(value);
  } else if (type == "-string") {
    value = plist::makeString(text);
  } else if (type == "-date") {
    // Apple's tool crashes on other text.
    value.type = plist::Value::DATE;
    value.string = text;

    if (!plist::normalizeDate(value.string)) {
      error = "Invalid date argument";
      return false;
    }
  } else if (type == "-data") {
    std::string bytes;

    if (!toData(text, bytes)) {
      error = "Invalid base64 data in argument";
      return false;
    }

    value = plist::makeData(bytes);
  } else if (type == "-xml") {
    // Also a fragment or the text of an OpenStep property list.
    plist::Loaded loaded;

    if (!plist::load(text, /*json=*/false, loaded) || loaded.hasSet) {
      error = "Unable to parse xml property list: " + loaded.error;
      return false;
    }

    value = loaded.value;
  } else if (type == "-json") {
    std::string reason;

    if (!plist::parseJSON(text, value, reason)) {
      error = "Unable to parse JSON: " + reason;
      return false;
    }
  } else if (type == "-array") {
    value = plist::makeArray();
  } else {
    value = plist::makeDict(); // -dictionary
  }

  return true;
}

bool insert(plist::Value &root, const std::string &path,
            const plist::Value &value, bool replace, bool append,
            std::string &error) {
  const std::vector<std::string> parts = splitKeyPath(path);
  const std::string unable = "Unable to insert value at key path " + path;
  plist::Value *parent = &root;

  for (size_t i = 0; i + 1 < parts.size(); ++i) {
    plist::Value *member = getMember(*parent, parts[i]);

    if (!member) {
      error = parent->isDict() || parent->isArray()
                  ? "Key path not found " + path
                  : unable;
      return false;
    }

    parent = member;
  }

  const std::string &last = parts.back();
  long long index = 0;

  if (!parent->isDict() &&
      (!parent->isArray() || !parseIndex(last, index))) {
    error = unable;
    return false;
  }

  if (parent->isArray() &&
      (index < 0 ||
       static_cast<unsigned long long>(index) > parent->size())) {
    error = "Index " + std::to_string(index) +
            " out of bounds in array at key path " + path;
    return false;
  }

  plist::Value *existing = getMember(*parent, last);

  // -replace ignores -append. -append on a missing value inserts it.
  if (!replace && existing) {
    if (append) {
      if (!existing->isArray()) {
        error = "Appending to a non-array at key path " + path;
        return false;
      }

      existing->append(value);
      return true;
    }

    if (parent->isDict()) {
      error = "Value already exists at key path " + path;
      return false;
    }
  }

  // Also -replace of an array member inserts, as measured.
  if (parent->isArray())
    parent->values.insert(
        parent->values.begin() + static_cast<std::ptrdiff_t>(index), value);
  else
    parent->set(last, value);

  return true;
}

bool remove(plist::Value &root, const std::string &path, std::string &error) {
  const std::vector<std::string> parts = splitKeyPath(path);
  plist::Value *parent = &root;

  for (size_t i = 0; parent && i + 1 < parts.size(); ++i)
    parent = getMember(*parent, parts[i]);

  plist::Value *member =
      parent ? getMember(*parent, parts.back()) : nullptr;

  if (!member) {
    error = "No value to remove at key path " + path;
    return false;
  }

  if (parent->isDict())
    parent->remove(parts.back());
  else
    parent->values.erase(parent->values.begin() +
                         (member - parent->values.data()));

  return true;
}

} // namespace edit
