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

#include "common/codesign/signature/entitlements.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

#include "common/crypto/der/der.h"
#include "common/codesign/signature/code-directory.h"

namespace signature {

namespace {

constexpr uint8_t TagEntitlements = der::ClassApplication | der::Constructed |
                                    16;
constexpr uint8_t TagDictionary = der::ClassContext | der::Constructed | 16;

// Deeper nesting is rejected, so that a crafted file cannot exhaust the
// stack.
constexpr int MaxDepth = 64;

// Apple's codesign on macOS 26 takes a value in at most this many dictionaries
// and arrays.
constexpr int MaxEntitlementDepth = 12;

// Reads the XML as narrowly as AMFIUnserializeXML, which Apple's codesign
// uses for entitlements, as far as measured on macOS 26: no CDATA sections,
// character references or CR between elements, no space in a tag except
// around attributes, <true/> and <false/> only in this form, integers without
// sign "+", spaces or capital hexadecimal digits. What follows the root value
// is not looked at. Structure and names are left to plist::parse().
class StrictXML {
public:
  explicit StrictXML(const std::string &text) : text(text), pos(0) {}

  // False if Apple's codesign would refuse the XML; 'line' then says where.
  bool check(int &line) {
    if (!text.compare(0, 3, "\xef\xbb\xbf"))
      pos = 3;

    int depth = 0;

    for (;;) {
      std::string name;
      Kind kind = END;

      if (!readTag(name, kind))
        break;

      if (kind == SKIPPED || name == "plist")
        continue;

      if (name == "dict" || name == "array") {
        depth += kind == OPEN ? 1 : kind == END ? -1 : 0;
      } else if (name == "true" || name == "false") {
        if (kind != EMPTY)
          break;
      } else if (name == "string" || name == "key" || name == "integer" ||
                 name == "data" || name == "real" || name == "date") {
        if (kind == END || (kind == EMPTY && name != "string"))
          break;

        if (kind == OPEN && !readContent(name))
          break;
      } else {
        break;
      }

      if (depth == 0)
        return true;
    }

    line = 1;

    for (size_t i = 0; i < pos && i < text.size(); ++i)
      line += text[i] == '\n';

    return false;
  }

private:
  enum Kind { OPEN, END, EMPTY, SKIPPED };

  const std::string &text;
  size_t pos;

  char get() const { return pos < text.size() ? text[pos] : '\0'; }

  bool accept(char c) {
    if (get() != c)
      return false;

    ++pos;
    return true;
  }

  void skipBlanks() {
    while (get() == ' ' || get() == '\t')
      ++pos;
  }

  static bool isNameCharacter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '-';
  }

  std::string readName() {
    const size_t start = pos;

    while (isNameCharacter(get()))
      ++pos;

    return text.substr(start, pos - start);
  }

  bool skipPast(const char *end) {
    const size_t found = text.find(end, pos);

    if (found == std::string::npos)
      return false;

    pos = found + strlen(end);
    return true;
  }

  bool readTag(std::string &name, Kind &kind) {
    while (get() == ' ' || get() == '\t' || get() == '\n')
      ++pos;

    if (!accept('<'))
      return false;

    kind = SKIPPED;

    if (accept('?'))
      return skipPast("?>");

    if (accept('!')) {
      if (!text.compare(pos, 2, "--")) {
        pos += 2;
        // "--" may only end a comment.
        return skipPast("--") && accept('>');
      }

      // CDATA and a DOCTYPE with declarations are refused.
      const size_t start = pos;
      return skipPast(">") &&
             text.substr(start, pos - start).find('[') == std::string::npos;
    }

    kind = accept('/') ? END : OPEN;
    name = readName();

    while (get() != '>' && get() != '/') {
      skipBlanks();

      readName();
      skipBlanks();

      if (!accept('='))
        return false;

      skipBlanks();

      if (!accept('"') || !skipPast("\""))
        return false;
    }

    if (accept('/'))
      kind = EMPTY;

    return accept('>');
  }

  // The text of an element and its end tag.
  bool readContent(const std::string &element) {
    const size_t start = pos;

    while (get() != '<') {
      if (get() == '\0')
        return false;

      if (accept('&')) {
        bool known = false;

        for (const char *entity : {"amp;", "lt;", "gt;", "quot;", "apos;"}) {
          if (!text.compare(pos, strlen(entity), entity)) {
            pos += strlen(entity);
            known = true;
            break;
          }
        }

        if (!known)
          return false;
      } else {
        ++pos;
      }
    }

    if (element == "integer" && !isNumber(text.substr(start, pos - start)))
      return false;

    std::string name;
    Kind kind = OPEN;
    return get() == '<' && readTag(name, kind) && kind == END &&
           name == element;
  }

  static bool isNumber(const std::string &number) {
    if (!number.compare(0, 2, "0x"))
      return number.size() > 2 &&
             number.find_first_not_of("0123456789abcdef", 2) ==
                 std::string::npos;

    const size_t digits = !number.empty() && number[0] == '-' ? 1 : 0;
    return number.size() > digits &&
           number.find_first_not_of("0123456789", digits) ==
               std::string::npos;
  }
};

bool encodeValue(const plist::Value &value, int depth, bool allowData,
                 util::Bytes &out, std::string &error);

bool encodeDictionary(const plist::Value &value, int depth, bool allowData,
                      util::Bytes &out, std::string &error) {
  if (!allowData && std::find(value.keys.begin(), value.keys.end(), "") !=
                        value.keys.end()) {
    error = "the entitlements have an empty key";
    return false;
  }

  // The last member of a repeated key counts, as for the reader.
  std::vector<std::pair<std::string, const plist::Value *>> members;

  for (size_t i = 0; i < value.keys.size(); ++i) {
    bool repeated = false;

    for (size_t k = i + 1; k < value.keys.size(); ++k)
      repeated = repeated || value.keys[k] == value.keys[i];

    if (!repeated)
      members.push_back(std::make_pair(value.keys[i], &value.values[i]));
  }

  std::sort(members.begin(), members.end(),
            [](const std::pair<std::string, const plist::Value *> &a,
               const std::pair<std::string, const plist::Value *> &b) {
              return a.first < b.first;
            });

  util::Bytes content;

  for (const auto &member : members) {
    util::Bytes entry = der::utf8String(member.first);

    if (!encodeValue(*member.second, depth + 1, allowData, entry, error))
      return false;

    util::append(content, der::encode(der::TagSequence, entry));
  }

  util::append(out, der::encode(TagDictionary, content));
  return true;
}

bool encodeValue(const plist::Value &value, int depth, bool allowData,
                 util::Bytes &out, std::string &error) {
  if (depth > (allowData ? MaxDepth : MaxEntitlementDepth)) {
    error = allowData ? "the constraint is nested too deeply"
                      : "the entitlements are nested too deeply";
    return false;
  }

  switch (value.type) {
  case plist::Value::BOOLEAN:
    util::append(out, der::boolean(value.boolean));
    return true;
  case plist::Value::INTEGER: {
    // The reader accepts up to 2^64 - 1; DER entitlements are signed 64-bit
    // integers.
    char *end = nullptr;
    errno = 0;
    const char *text = value.string.c_str();
    // A leading zero does not make it octal.
    const int base = value.string.find_first_of("xX") == std::string::npos
                         ? 10
                         : 16;
    const long long number = strtoll(text, &end, base);

    if (*end || errno) {
      error = "the integer " + value.string + " is too large for the " +
              (allowData ? "constraint" : "entitlements");
      return false;
    }

    util::append(out, der::integer(number));
    return true;
  }
  case plist::Value::STRING:
    util::append(out, der::utf8String(value.string));
    return true;
  case plist::Value::ARRAY: {
    util::Bytes content;

    for (const plist::Value &element : value.values) {
      if (!encodeValue(element, depth + 1, allowData, content, error))
        return false;
    }

    util::append(out, der::encode(der::TagSequence, content));
    return true;
  }
  case plist::Value::DICT:
    return encodeDictionary(value, depth, allowData, out, error);
  case plist::Value::DATA:
    if (allowData) {
      util::append(out, der::octetString(util::toBytes(value.string)));
      return true;
    }

    // Fall through.
  default:
    if (allowData) {
      error = "unsupported value type in constraint";
      return false;
    }

    error = "the entitlements may only have booleans, integers, strings, "
            "arrays and dictionaries";
    return false;
  }
}

bool decodeValue(const der::Element &element, int depth, plist::Value &value,
                 std::string &error);

bool decodeDictionary(const der::Element &element, int depth,
                      plist::Value &value, std::string &error) {
  value = plist::makeDict();
  der::Reader reader(element);

  while (!reader.atEnd()) {
    der::Element entry, key, member;

    if (!reader.read(der::TagSequence, entry)) {
      error = "invalid dictionary in the DER entitlements";
      return false;
    }

    der::Reader entryReader(entry);
    std::string name;
    plist::Value memberValue;

    if (!entryReader.read(der::TagUTF8String, key) ||
        !der::parseString(key, name) || !entryReader.next(member) ||
        !entryReader.atEnd()) {
      error = "invalid dictionary in the DER entitlements";
      return false;
    }

    if (!decodeValue(member, depth + 1, memberValue, error))
      return false;

    value.set(name, memberValue);
  }

  return true;
}

bool decodeValue(const der::Element &element, int depth, plist::Value &value,
                 std::string &error) {
  if (depth > MaxDepth) {
    error = "the DER entitlements are nested too deeply";
    return false;
  }

  switch (element.tag) {
  case der::TagBoolean:
    if (element.size != 1) {
      error = "invalid boolean in the DER entitlements";
      return false;
    }

    value = plist::makeBoolean(element.content[0] != 0);
    return true;
  case der::TagInteger: {
    int64_t number = 0;

    if (!der::parseInteger(element, number)) {
      error = "invalid integer in the DER entitlements";
      return false;
    }

    value = plist::makeInteger(number);
    return true;
  }
  case der::TagUTF8String:
    value = plist::makeString(
        std::string(element.content, element.content + element.size));
    return true;
  case der::TagSequence: {
    value = plist::makeArray();
    der::Reader reader(element);

    while (!reader.atEnd()) {
      der::Element child;
      plist::Value childValue;

      if (!reader.next(child)) {
        error = "invalid array in the DER entitlements";
        return false;
      }

      if (!decodeValue(child, depth + 1, childValue, error))
        return false;

      value.append(childValue);
    }

    return true;
  }
  case TagDictionary:
    return decodeDictionary(element, depth, value, error);
  default:
    error = "unknown type in the DER entitlements";
    return false;
  }
}

const std::string *findRepeatedKey(const plist::Value &value) {
  std::vector<std::string> keys = value.keys;
  std::sort(keys.begin(), keys.end());
  const auto repeated = std::adjacent_find(keys.begin(), keys.end());

  if (repeated != keys.end())
    return &*std::find(value.keys.begin(), value.keys.end(), *repeated);

  for (const plist::Value &element : value.values) {
    if (const std::string *key = findRepeatedKey(element))
      return key;
  }

  return nullptr;
}

} // unnamed namespace

bool encodeEntitlements(const std::string &plist, util::Bytes &der,
                        std::string &error, bool preserved) {
  // Apple's codesign refuses a binary property list, which would go into the
  // XML slot as it is.
  if (!plist.compare(0, 6, "bplist")) {
    error = "the entitlements are a binary property list, not XML";
    return false;
  }

  plist::Value root;

  if (!plist::parse(plist, root)) {
    error = "the entitlements are not a valid property list";
    return false;
  }

  int line = 0;

  if (!preserved && !StrictXML(plist).check(line)) {
    error = "syntax error near line " + std::to_string(line);
    return false;
  }

  if (!root.isDict()) {
    error = "the entitlements are not a dictionary";
    return false;
  }

  if (const std::string *key = findRepeatedKey(root)) {
    error = "the entitlements have the key \"" + *key + "\" twice";
    return false;
  }

  return encodeDictionaryDER(root, /*allowData=*/false, der, error);
}

bool encodeDictionaryDER(const plist::Value &root, bool allowData,
                         util::Bytes &der, std::string &error) {
  util::Bytes content = der::integer(1);

  if (!encodeDictionary(root, 0, allowData, content, error))
    return false;

  der = der::encode(TagEntitlements, content);
  return true;
}

bool decodeEntitlements(const util::Bytes &data, plist::Value &value,
                        std::string &error) {
  der::Reader reader(data);
  der::Element top, version, dictionary;
  int64_t number = 0;

  if (!reader.read(TagEntitlements, top) || !reader.atEnd()) {
    error = "invalid DER entitlements";
    return false;
  }

  der::Reader content(top);

  if (!content.read(der::TagInteger, version) ||
      !der::parseInteger(version, number) || number != 1 ||
      !content.read(TagDictionary, dictionary) || !content.atEnd()) {
    error = "invalid DER entitlements";
    return false;
  }

  return decodeDictionary(dictionary, 0, value, error);
}

} // namespace signature
