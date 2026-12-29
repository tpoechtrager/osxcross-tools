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

#include "common/base/plist/plist.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/base/util/civil-time.h"
#include "common/base/util/text.h"
#include "common/base/xml/scanner.h"

namespace plist {
namespace {

constexpr int MaxDepth = 64;

const Value NoValue;

// The shortest text that reads back as the same double, such as "10.5".
// Infinity and NaN are written as in XML property lists.
std::string formatReal(double real) {
  if (std::isnan(real))
    return "nan";

  if (std::isinf(real))
    return real < 0 ? "-infinity" : "+infinity";

  char text[32];

  for (int precision = 1; precision <= 17; ++precision) {
    snprintf(text, sizeof(text), "%.*g", precision, real);
    if (strtod(text, nullptr) == real)
      break;
  }

  return text;
}

// Seconds from the Unix epoch (1970-01-01) to Apple's reference date
// (2001-01-01 00:00:00 UTC), from which binary property lists count dates.
constexpr int64_t AppleEpochOffset = 978307200;

constexpr int64_t SecondsPerDay = 86400;

// A date of a binary property list, given in seconds since 2001-01-01
// 00:00:00 UTC, in ISO 8601 as XML property lists write it:
// "2026-11-19T12:00:00Z", "-028-12-03T06:13:20Z". Fractions of a second
// are dropped. False if the year does not fit in 32 bits (about +-6.8e16
// seconds); CoreFoundation writes a wrong date for such a value (measured
// with plutil on macOS 26), and the same text for the other years.
bool formatDate(double seconds, std::string &text) {
  if (std::isnan(seconds) || std::fabs(seconds) > 6.8e16)
    return false;

  const util::CivilTime date = util::toCivilTime(
      static_cast<int64_t>(std::floor(seconds)) + AppleEpochOffset);

  if (date.year < std::numeric_limits<int32_t>::min() ||
      date.year > std::numeric_limits<int32_t>::max())
    return false;

  // Large enough for any long long, so that GCC does not warn about
  // truncation; the year is checked above.
  char buffer[128];
  snprintf(buffer, sizeof(buffer), "%04lld-%02d-%02dT%02d:%02d:%02dZ",
           static_cast<long long>(date.year), date.month, date.day, date.hour,
           date.minute, date.second);
  text = buffer;
  return true;
}

//
// XML property lists
//

// The date of an XML <date> in seconds since 2001-01-01 00:00:00 UTC, as
// CoreFoundation reads it (measured with plutil on macOS 26). The text is
// "[-]<year>-MM-DDTHH:MM:SSZ": any number of year digits and exactly two
// for each other field. The year and its distance from 2001 wrap to 32
// bits. Month 0 is January, 13 is January of the next year, and 14 to 99
// add no days. Days, hours, minutes and seconds beyond their range carry
// over. False for other text.
bool parseDate(const std::string &text, double &seconds) {
  size_t pos = 0;
  const bool negative = !text.empty() && text[0] == '-';
  pos += negative;
  const size_t digits = pos;
  uint32_t year = 0;

  while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9')
    year = year * 10u + static_cast<uint32_t>(text[pos++] - '0');

  if (pos == digits)
    return false;

  // Month, day, hour, minute, second.
  static const char Separators[] = "--T::";
  int64_t field[5];

  for (size_t i = 0; i < 5; ++i) {
    if (text.size() - pos < 3 || text[pos] != Separators[i] ||
        text[pos + 1] < '0' || text[pos + 1] > '9' || text[pos + 2] < '0' ||
        text[pos + 2] > '9')
      return false;

    field[i] = (text[pos + 1] - '0') * 10 + (text[pos + 2] - '0');
    pos += 3;
  }

  if (text.size() - pos != 1 || text[pos] != 'Z')
    return false;

  if (negative)
    year = 0u - year;

  const uint32_t distance = year - 2001u;
  const int64_t fullYear =
      2001 + (distance >= 0x80000000u
                  ? static_cast<int64_t>(distance) - 0x100000000LL
                  : static_cast<int64_t>(distance));
  static const int64_t DaysBeforeMonth[] = {0,   0,   31,  59,  90,
                                            120, 151, 181, 212, 243,
                                            273, 304, 334, 365};
  const int64_t month = field[0];
  int64_t days =
      util::toSeconds({fullYear, 1, 1, 0, 0, 0}) / SecondsPerDay;

  if (month <= 13) {
    const bool leap = fullYear % 4 == 0 &&
                      (fullYear % 100 != 0 || fullYear % 400 == 0);
    days += DaysBeforeMonth[month] + (month >= 3 && leap);
  }

  days += field[1] - 1;
  // At most about 7.9e11 days, far from an overflow.
  seconds = static_cast<double>(days * SecondsPerDay + field[2] * 3600 +
                                field[3] * 60 + field[4] - AppleEpochOffset);
  return true;
}

// An <integer>: decimal with an optional sign, or hexadecimal with "0x",
// from -2^63 to 2^64 - 1, the same range as in binary property lists.
bool isInteger(const std::string &text) {
  size_t pos = 0;
  const bool negative = !text.empty() && text[0] == '-';

  if (!text.empty() && (text[0] == '+' || text[0] == '-'))
    ++pos;

  const bool hex = !text.compare(pos, 2, "0x") || !text.compare(pos, 2, "0X");
  const uint64_t base = hex ? 16 : 10;
  uint64_t magnitude = 0;

  if (hex)
    pos += 2;

  if (pos == text.size())
    return false;

  for (; pos < text.size(); ++pos) {
    const char c = text[pos];
    uint64_t digit;

    if (c >= '0' && c <= '9')
      digit = c - '0';
    else if (hex && c >= 'a' && c <= 'f')
      digit = c - 'a' + 10;
    else if (hex && c >= 'A' && c <= 'F')
      digit = c - 'A' + 10;
    else
      return false;

    if (magnitude > (UINT64_MAX - digit) / base)
      return false;

    magnitude = magnitude * base + digit;
  }

  return !negative || magnitude <= (uint64_t(1) << 63);
}

bool isElement(const std::string &name) {
  static const char *const Elements[] = {"plist",   "dict", "array", "string",
                                         "integer", "real", "date",  "data",
                                         "true",    "false"};

  for (const char *element : Elements) {
    if (name == element)
      return true;
  }

  return false;
}

// The text of a <real> as CoreFoundation reads it: a decimal number, or
// "inf", "infinity" or "nan" with any case and an optional sign.
bool isReal(const std::string &text) {
  size_t pos = !text.empty() && (text[0] == '+' || text[0] == '-');
  std::string word;

  for (size_t i = pos; i < text.size(); ++i)
    word += static_cast<char>(text[i] | 0x20);

  if (word == "inf" || word == "infinity" || word == "nan")
    return true;

  const size_t start = pos;
  size_t digits = 0;

  for (; pos < text.size() && text[pos] >= '0' && text[pos] <= '9'; ++pos)
    ++digits;

  if (pos < text.size() && text[pos] == '.') {
    for (++pos; pos < text.size() && text[pos] >= '0' && text[pos] <= '9';
         ++pos)
      ++digits;
  }

  if (pos == start || !digits)
    return false;

  if (pos < text.size() && (text[pos] | 0x20) == 'e') {
    ++pos;
    pos += pos < text.size() && (text[pos] == '+' || text[pos] == '-');

    if (pos == text.size())
      return false;

    for (; pos < text.size() && text[pos] >= '0' && text[pos] <= '9'; ++pos) {
    }
  }

  return pos == text.size();
}

// The base64 of a <data> element as CoreFoundation decodes it: other
// characters are skipped, '=' counts as a zero digit, and only whole groups
// of four give bytes (measured with plutil of macOS 27).
std::string decodeDataElement(const std::string &text) {
  std::string out;
  uint32_t buffer = 0;
  unsigned count = 0, padding = 0;

  for (char c : text) {
    int sextet = -1;

    if (c == '=') {
      ++padding;
      sextet = 0;
    } else {
      if (c != ' ' && c != '\t' && c != '\n' && c != '\r')
        padding = 0;

      if (c >= 'A' && c <= 'Z')
        sextet = c - 'A';
      else if (c >= 'a' && c <= 'z')
        sextet = c - 'a' + 26;
      else if (c >= '0' && c <= '9')
        sextet = c - '0' + 52;
      else if (c == '+')
        sextet = 62;
      else if (c == '/')
        sextet = 63;
    }

    if (sextet < 0)
      continue;

    buffer = buffer << 6 | static_cast<uint32_t>(sextet);

    if (++count % 4)
      continue;

    out += static_cast<char>(buffer >> 16 & 0xff);

    if (padding < 2)
      out += static_cast<char>(buffer >> 8 & 0xff);

    if (padding < 1)
      out += static_cast<char>(buffer & 0xff);
  }

  return out;
}

// A tag: <name ...>, <name .../> or </name>.
struct Tag {
  Tag() : closing(false), empty(false), hasAttributes(false) {}

  std::string name;
  bool closing;       // </name>
  bool empty;         // <name/>
  bool hasAttributes; // <name a="b">; only <plist> may have them
};

// The rules of the XML scanner for property lists: the attributes of a tag are
// not read, a reference has at most 8 digits, and the nesting is limited by
// the container depth of the parser, not by the scanner.
xml::Settings xmlSettings(bool lenient) {
  xml::Settings settings;
  settings.opaqueAttributes = true;
  settings.maxDepth = 0;
  settings.maxReferenceDigits = 8;
  settings.acceptNul = lenient;
  return settings;
}

// Recursive descent over the tokens of the XML scanner. The current token is
// read when it is needed and stays until it is used.
struct XMLParser {
  // 'lenient' reads what CoreFoundation reads, see parseLenientXML().
  explicit XMLParser(const std::string &input, bool lenient = false)
      : text(input), scanner(input.data(), input.size(), xmlSettings(lenient)),
        have(false), lenient(lenient) {}

  const std::string &text;
  xml::Scanner scanner;
  xml::Token token;
  bool have;    // token has not been used yet
  bool lenient;
  std::string error; // the first thing that failed, for parseLenientXML()

  // The line of a byte, counted from 1.
  std::string line(size_t offset) const {
    size_t count = 1;

    for (size_t i = 0; i < offset && i < text.size(); ++i)
      count += text[i] == '\n';

    return std::to_string(count);
  }

  bool fail(const std::string &message) {
    if (error.empty())
      error = message;

    return false;
  }

  // For a message about the last token that was read.
  bool failAt(const std::string &message) {
    return fail(message + " at line " + line(token.offset));
  }

  // Reads the current token if there is none. False if the XML is not
  // well-formed.
  bool look() {
    if (!have)
      have = scanner.next(token);

    if (!have) {
      const xml::Error &failure = scanner.error();

      if (failure.code == xml::Error::UNKNOWN_ENTITY ||
          failure.code == xml::Error::INVALID_CHAR_REFERENCE)
        return fail("Encountered unknown ampersand-escape sequence at line " +
                    line(failure.offset));

      return fail("Malformed XML at line " + line(failure.offset));
    }

    return true;
  }

  bool isBlank() const {
    for (size_t i = 0; i < token.size; ++i) {
      const char c = token.data[i];

      if (c != ' ' && c != '\t' && c != '\n' && c != '\r')
        return false;
    }

    return true;
  }

  // Skip whitespace, comments, the XML declaration and the DOCTYPE. Stops in
  // front of a tag or at the end; false if anything else is there.
  bool skipMisc() {
    for (;;) {
      if (!look())
        return false;

      switch (token.kind) {
      case xml::Token::TEXT:
        if (!isBlank())
          return failAt("Unexpected text");

        break;
      case xml::Token::COMMENT:
      case xml::Token::PI:
      case xml::Token::DOCTYPE:
        break;
      case xml::Token::START_TAG:
      case xml::Token::END_TAG:
      case xml::Token::END:
        return true;
      default:
        return failAt("Unexpected markup");
      }

      have = false;
    }
  }

  // The next tag after whitespace and comments.
  bool readTag(Tag &tag) {
    if (!skipMisc())
      return false;

    if (token.kind != xml::Token::START_TAG &&
        token.kind != xml::Token::END_TAG)
      return fail("Encountered unexpected EOF");

    tag = Tag();
    tag.name.assign(token.data, token.size);
    tag.closing = token.kind == xml::Token::END_TAG;
    tag.empty = token.empty;
    tag.hasAttributes = token.hasAttributes;
    have = false;
    return true;
  }

  // The text of an element up to its end tag </name>, with entities and
  // CDATA sections resolved. Only comments may stand in it besides text.
  bool readText(const std::string &name, std::string &out) {
    for (;;) {
      if (!look())
        return false;

      have = false;

      switch (token.kind) {
      case xml::Token::TEXT:
      case xml::Token::CDATA:
        out.append(token.data, token.size);
        break;
      case xml::Token::REFERENCE:
        out += token.decoded;
        break;
      case xml::Token::COMMENT:
        break;
      case xml::Token::END_TAG:
        return std::string(token.data, token.size) == name ||
               failAt("Close tag does not match open tag " + name);
      case xml::Token::END:
        return fail("Encountered unexpected EOF");
      default:
        return failAt("Unexpected markup in <" + name + ">");
      }
    }
  }

  // The end tag </name>, after whitespace and comments.
  bool readEndTag(const std::string &name) {
    Tag tag;
    return readTag(tag) &&
           ((tag.closing && tag.name == name) ||
            failAt("Close tag does not match open tag " + name));
  }

  // True if the next tag is an end tag; whitespace and comments before it
  // are skipped.
  bool atEndTag() { return skipMisc() && token.kind == xml::Token::END_TAG; }

  // The value that starts with tag; depth is the number of dictionaries
  // and arrays it is nested in.
  bool parseValue(const Tag &tag, Value &value, int depth) {
    const std::string &name = tag.name;

    if (tag.closing || (tag.hasAttributes && !lenient))
      return failAt("Unexpected tag " + name);

    if (name == "dict" || name == "array") {
      if (depth >= MaxDepth)
        return failAt("Values are nested too deeply");

      return name == "dict" ? parseDict(tag, value, depth)
                            : parseArray(tag, value, depth);
    }

    if (name == "true" || name == "false") {
      value.type = Value::BOOLEAN;
      value.boolean = name == "true";
      return tag.empty || readEndTag(name);
    }

    std::string content;

    if (!tag.empty && !readText(name, content))
      return false;

    // CoreFoundation reads a <key> outside of a dictionary as a string.
    if (name == "string" || (lenient && name == "key")) {
      value.type = Value::STRING;
      value.string = content;
    } else if (name == "integer") {
      value.type = Value::INTEGER;
      value.string = lenient ? content : util::trimSpace(content);

      if (!isInteger(value.string))
        return failAt(content.empty() ? "Encountered empty <integer>"
                                      : "Invalid <integer>");
    } else if (name == "real") {
      value.type = Value::REAL;
      value.string = util::trimSpace(content);

      if (lenient ? !isReal(content) : value.string.empty())
        return failAt("Encountered misformatted real");
    } else if (name == "date") {
      // Unlike CoreFoundation, parse() accepts whitespace around the date.
      value.type = Value::DATE;
      value.string = lenient ? content : util::trimSpace(content);
      double seconds;

      if (!parseDate(value.string, seconds))
        return failAt("Could not interpret <date>");
    } else if (name == "data") {
      value.type = Value::DATA;

      if (lenient)
        value.string = decodeDataElement(content);
      else if (!util::decodeBase64(content, value.string))
        return failAt("Could not interpret <data>");
    } else {
      // An unknown element, or a <key> outside a dictionary.
      return failAt("Encountered unknown tag " + name);
    }

    return true;
  }

  bool parseValue(Value &value, int depth) {
    Tag tag;
    return skipMisc() && readTag(tag) && parseValue(tag, value, depth);
  }

  // <dict>: <key> elements, each followed by its value.
  bool parseDict(const Tag &tag, Value &value, int depth) {
    value.type = Value::DICT;

    if (tag.empty)
      return true;

    while (!atEndTag()) {
      Tag keyTag;
      std::string key;

      if (!readTag(keyTag))
        return false;

      if (keyTag.closing || (keyTag.hasAttributes && !lenient))
        return failAt("Found non-key inside <dict>");

      if (keyTag.name != "key")
        return failAt(isElement(keyTag.name)
                          ? "Found non-key inside <dict>"
                          : "Encountered unknown tag " + keyTag.name);

      if (!keyTag.empty && !readText("key", key))
        return false;

      value.keys.push_back(key);
      value.values.push_back(Value());

      if (atEndTag())
        return failAt("Value missing for key inside <dict>");

      if (!parseValue(value.values.back(), depth + 1))
        return false;
    }

    return readEndTag("dict");
  }

  bool parseArray(const Tag &tag, Value &value, int depth) {
    value.type = Value::ARRAY;

    if (tag.empty)
      return true;

    while (!atEndTag()) {
      value.values.push_back(Value());

      if (!parseValue(value.values.back(), depth + 1))
        return false;
    }

    return readEndTag("array");
  }

  // The whole document: one value, usually inside <plist version="1.0">.
  bool parseDocument(Value &value) {
    // A UTF-8 byte order mark is allowed (the scanner skips it); other
    // encodings are not supported.
    Tag tag;

    if (!skipMisc() || !readTag(tag))
      return false;

    if (tag.name == "plist" && !tag.closing) {
      if (tag.empty || atEndTag())
        return fail("Encountered empty plist tag");

      if (!parseValue(value, 0))
        return false;

      if (!atEndTag())
        return token.kind == xml::Token::END
                   ? fail("Encountered unexpected EOF")
                   : failAt("Encountered unexpected element (a plist can only "
                            "include one object)");

      if (!readEndTag("plist"))
        return false;
    } else if (!parseValue(tag, value, 0)) {
      return false;
    }

    // CoreFoundation does not look at what follows the value.
    return lenient || (skipMisc() && token.kind == xml::Token::END);
  }
};

//
// Binary property lists (bplist00)
//

// The layout, after the 8-byte header "bplist00": the objects, then a table
// with the offset of each object, then a 32-byte trailer. Objects refer to
// each other by their index in the offset table.
struct BinaryParser {
  explicit BinaryParser(const std::string &input)
      : data(input), offsetSize(), refSize(), numObjects(), topObject(),
        offsetTable(), memoryUsed(), memoryLimit(), hasSet(false) {}

  const std::string &data;
  size_t offsetSize;    // bytes per entry of the offset table
  size_t refSize;       // bytes per object reference
  uint64_t numObjects;
  uint64_t topObject;   // the root object
  uint64_t offsetTable; // where the offset table starts; the objects end here
  uint64_t memoryUsed;  // bytes of values, strings and data created so far
  uint64_t memoryLimit;
  bool hasSet;          // a set became an array

  // Reserve n bytes of the memory budget; false if it is used up.
  bool reserveBytes(uint64_t n) {
    if (n > memoryLimit - memoryUsed)
      return false;

    memoryUsed += n;
    return true;
  }

  // Reserve the memory of n values, not counting their strings and data.
  bool reserveValues(uint64_t n) {
    return n <= UINT64_MAX / sizeof(Value) && reserveBytes(n * sizeof(Value));
  }

  // A big-endian unsigned number of size bytes at pos; the caller checks
  // that they are inside data.
  uint64_t readUInt(uint64_t pos, size_t size) const {
    uint64_t result = 0;

    for (size_t i = 0; i < size; ++i)
      result = (result << 8) | static_cast<unsigned char>(data[pos + i]);

    return result;
  }

  bool readTrailer() {
    if (data.size() < 8 + 32)
      return false;

    const uint64_t trailer = data.size() - 32;

    offsetSize = static_cast<unsigned char>(data[trailer + 6]);
    refSize = static_cast<unsigned char>(data[trailer + 7]);
    numObjects = readUInt(trailer + 8, 8);
    topObject = readUInt(trailer + 16, 8);
    offsetTable = readUInt(trailer + 24, 8);

    if (offsetSize < 1 || offsetSize > 8 || refSize < 1 || refSize > 8)
      return false;

    if (!numObjects || topObject >= numObjects)
      return false;

    // The offset table lies between the objects and the trailer.
    if (offsetTable < 8 || offsetTable > trailer ||
        numObjects > (trailer - offsetTable) / offsetSize)
      return false;

    // Binary objects can be shared, but the parsed tree owns a copy for each
    // reference. Charge each value and each copied string or data payload
    // against a budget of 128 times the input size plus 1 MiB.
    // Temporary reference vectors and allocator overhead are outside this
    // estimate.
    memoryLimit = 128 * static_cast<uint64_t>(data.size()) + 1024 * 1024;
    return true;
  }

  // The start of object ref in data.
  bool objectStart(uint64_t ref, uint64_t &pos) const {
    if (ref >= numObjects)
      return false;

    pos = readUInt(offsetTable + ref * offsetSize, offsetSize);
    return pos >= 8 && pos < offsetTable;
  }

  // The size of a string, array and the like: the low nibble of the marker,
  // or an integer object that follows the marker if the nibble is 0xF.
  bool readCount(unsigned nibble, uint64_t &pos, uint64_t &count) const {
    if (nibble != 0xF) {
      count = nibble;
      return true;
    }

    if (pos >= offsetTable)
      return false;

    const unsigned marker = static_cast<unsigned char>(data[pos++]);
    const size_t size = size_t(1) << (marker & 0x0F);

    if ((marker & 0xF0) != 0x10 || size > 8 || size > offsetTable - pos)
      return false;

    count = readUInt(pos, size);
    pos += size;
    return true;
  }

  // Read count references of refSize bytes at pos.
  bool readRefs(uint64_t pos, uint64_t count, std::vector<uint64_t> &refs) {
    if (count > (offsetTable - pos) / refSize)
      return false;

    refs.resize(count);

    for (uint64_t i = 0; i < count; ++i)
      refs[i] = readUInt(pos + i * refSize, refSize);

    return true;
  }

  bool parseObject(uint64_t ref, Value &value, int depth) {
    uint64_t pos;

    // The caller has reserved this value in the budget.
    if (depth > MaxDepth || !objectStart(ref, pos))
      return false;

    const unsigned marker = static_cast<unsigned char>(data[pos++]);
    const unsigned nibble = marker & 0x0F;
    const uint64_t available = offsetTable - pos;
    uint64_t count = 0;

    switch (marker >> 4) {
    case 0x0:
      if (marker == 0x00) // null
        return true;

      if (marker != 0x08 && marker != 0x09)
        return false;

      value.type = Value::BOOLEAN;
      value.boolean = marker == 0x09;
      return true;
    case 0x1:
      return parseInteger(pos, nibble, value);
    case 0x2:
      return parseReal(pos, nibble, value);
    case 0x3: {
      if (marker != 0x33 || available < 8)
        return false;

      const uint64_t bits = readUInt(pos, 8);
      double seconds;
      memcpy(&seconds, &bits, sizeof(seconds));
      value.type = Value::DATE;
      value.seconds = seconds;
      return formatDate(seconds, value.string);
    }
    case 0x4: // data
    case 0x5: // ASCII string
      if (!readCount(nibble, pos, count) || count > offsetTable - pos ||
          !reserveBytes(count))
        return false;

      value.type = marker >> 4 == 0x4 ? Value::DATA : Value::STRING;
      value.string.assign(data, pos, count);

      if (value.type == Value::STRING) {
        for (char c : value.string) {
          if (static_cast<unsigned char>(c) >= 0x80)
            return false;
        }
      }

      return true;
    case 0x6: // UTF-16BE string; count is the number of 16-bit units
      // In UTF-8, two bytes of UTF-16 take up to three bytes.
      if (!readCount(nibble, pos, count) || count > (offsetTable - pos) / 2 ||
          !reserveBytes(3 * count))
        return false;

      value.type = Value::STRING;
      return decodeUTF16(pos, count, value.string);
    case 0x8: { // UID
      const size_t size = nibble + 1;

      if (size > 8 || size > available)
        return false;

      value.type = Value::UID;
      value.string = std::to_string(readUInt(pos, size));
      return true;
    }
    case 0xA: // array
    case 0xB: // ordered set
    case 0xC: { // set
      std::vector<uint64_t> refs;

      // Like XML: at most MaxDepth containers inside each other.
      if (depth >= MaxDepth || !readCount(nibble, pos, count) ||
          !reserveValues(count) || !readRefs(pos, count, refs))
        return false;

      hasSet |= marker >> 4 != 0xA;
      value.type = Value::ARRAY;
      value.values.resize(count);

      for (uint64_t i = 0; i < count; ++i) {
        if (!parseObject(refs[i], value.values[i], depth + 1))
          return false;
      }

      return true;
    }
    case 0xD: { // dictionary: count key references, then count values
      std::vector<uint64_t> refs;

      // A key is a value of its own while it is read.
      if (depth >= MaxDepth || !readCount(nibble, pos, count) ||
          count > UINT64_MAX / 2 || !reserveValues(2 * count) ||
          !readRefs(pos, 2 * count, refs))
        return false;

      value.type = Value::DICT;
      value.keys.resize(count);
      value.values.resize(count);

      for (uint64_t i = 0; i < count; ++i) {
        Value key;

        if (!parseObject(refs[i], key, depth + 1) || !key.isString())
          return false;

        value.keys[i] = std::move(key.string);

        if (!parseObject(refs[count + i], value.values[i], depth + 1))
          return false;
      }

      return true;
    }
    default:
      return false;
    }
  }

  // An integer of 1, 2, 4, 8 or 16 bytes. Those of 1, 2 and 4 bytes are
  // unsigned, those of 8 bytes signed.
  bool parseInteger(uint64_t pos, unsigned nibble, Value &value) const {
    const size_t size = size_t(1) << nibble;

    if (nibble > 4 || size > offsetTable - pos)
      return false;

    value.type = Value::INTEGER;

    if (size < 8) {
      value.string = std::to_string(readUInt(pos, size));
      return true;
    }

    const uint64_t bits = readUInt(pos + size - 8, 8);

    // 16 bytes: Apple's and Python's writers use them for numbers from 2^63
    // to 2^64 - 1, with the upper 8 bytes 0. The range from -2^63 to
    // 2^64 - 1 is accepted, the same as for XML.
    if (size == 16) {
      const uint64_t high = readUInt(pos, 8);

      if (!high) {
        value.string = std::to_string(bits);
        return true;
      }

      if (high != UINT64_MAX || !(bits >> 63))
        return false;
    }

    int64_t integer;
    memcpy(&integer, &bits, sizeof(integer));
    value.string = std::to_string(integer);
    return true;
  }

  // A real of 4 (float) or 8 bytes (double).
  bool parseReal(uint64_t pos, unsigned nibble, Value &value) const {
    double real;

    if (nibble == 2 && offsetTable - pos >= 4) {
      const uint32_t bits = static_cast<uint32_t>(readUInt(pos, 4));
      float single;
      memcpy(&single, &bits, sizeof(single));
      real = single;
    } else if (nibble == 3 && offsetTable - pos >= 8) {
      const uint64_t bits = readUInt(pos, 8);
      memcpy(&real, &bits, sizeof(real));
    } else {
      return false;
    }

    value.type = Value::REAL;
    value.string = formatReal(real);
    return true;
  }

  // count UTF-16BE units at pos, as UTF-8. False for a surrogate without
  // its other half.
  bool decodeUTF16(uint64_t pos, uint64_t count, std::string &out) const {
    for (uint64_t i = 0; i < count; ++i) {
      unsigned code = static_cast<unsigned>(readUInt(pos + 2 * i, 2));

      if (code >= 0xDC00 && code <= 0xDFFF)
        return false;

      if (code >= 0xD800 && code <= 0xDBFF) {
        if (++i == count)
          return false;

        const unsigned low = static_cast<unsigned>(readUInt(pos + 2 * i, 2));

        if (low < 0xDC00 || low > 0xDFFF)
          return false;

        code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
      }

      util::appendUTF8(out, code);
    }

    return true;
  }

  bool parseDocument(Value &value) {
    return readTrailer() && reserveValues(1) &&
           parseObject(topObject, value, 0);
  }
};

} // unnamed namespace

const Value &Value::operator[](const char *key) const {
  if (type == DICT) {
    // The last member with this key counts, as with Clang and Apple's
    // CoreFoundation.
    for (size_t i = keys.size(); i > 0; --i) {
      if (keys[i - 1] == key)
        return values[i - 1];
    }
  }

  return NoValue;
}

const Value &Value::operator[](int index) const {
  if (type == ARRAY && index >= 0 && static_cast<size_t>(index) < size())
    return values[index];

  return NoValue;
}

void Value::set(const std::string &key, const Value &value) {
  for (size_t i = keys.size(); i > 0; --i) {
    if (keys[i - 1] == key) {
      values[i - 1] = value;
      return;
    }
  }

  keys.push_back(key);
  values.push_back(value);
}

void Value::remove(const std::string &key) {
  for (size_t i = keys.size(); i > 0; --i) {
    if (keys[i - 1] == key) {
      keys.erase(keys.begin() + static_cast<std::ptrdiff_t>(i - 1));
      values.erase(values.begin() + static_cast<std::ptrdiff_t>(i - 1));
    }
  }
}

void Value::append(const Value &value) { values.push_back(value); }

Value makeString(const std::string &text) {
  Value value;
  value.type = Value::STRING;
  value.string = text;
  return value;
}

Value makeInteger(long long number) {
  Value value;
  value.type = Value::INTEGER;
  value.string = std::to_string(number);
  return value;
}

Value makeBoolean(bool boolean) {
  Value value;
  value.type = Value::BOOLEAN;
  value.boolean = boolean;
  return value;
}

Value makeData(const std::string &bytes) {
  Value value;
  value.type = Value::DATA;
  value.string = bytes;
  return value;
}

Value makeArray() {
  Value value;
  value.type = Value::ARRAY;
  return value;
}

Value makeDict() {
  Value value;
  value.type = Value::DICT;
  return value;
}

bool parse(const std::string &data, Value &value) {
  Value result;
  bool ok;

  // Newer binary formats, such as bplist15 and bplist16, are not supported.
  if (!data.compare(0, 6, "bplist")) {
    BinaryParser parser(data);
    ok = !data.compare(0, 8, "bplist00") && parser.parseDocument(result);
  } else {
    // __TEXT,__info_plist of some of Apple's binaries, such as dyld, ends
    // with a NUL byte, which Apple's codesign ignores.
    const size_t end = data.find_last_not_of('\0');
    const std::string text =
        data.substr(0, end == std::string::npos ? 0 : end + 1);
    // Python's plistlib and Apple's plutil reject documents that are not
    // UTF-8; the other characters and the line ends are taken as they are,
    // as CoreFoundation does.
    ok = util::isUTF8(text);

    if (ok) {
      XMLParser parser(text);
      ok = parser.parseDocument(result);
    }
  }

  // value is replaced only now, as data may be part of it.
  if (!ok)
    result = Value();

  std::swap(value, result);
  return ok;
}

bool parseLenientXML(const std::string &text, Value &value,
                     std::string &error) {
  Value result;
  XMLParser parser(text, /*lenient=*/true);
  const bool ok = parser.parseDocument(result);

  if (!ok) {
    result = Value();
    error = parser.error.empty() ? "Malformed XML" : parser.error;
  }

  std::swap(value, result);
  return ok;
}

bool parseBinary(const std::string &data, Value &value, bool &hasSet) {
  Value result;
  BinaryParser parser(data);
  const bool ok =
      !data.compare(0, 8, "bplist00") && parser.parseDocument(result);

  if (!ok)
    result = Value();

  hasSet = ok && parser.hasSet;
  std::swap(value, result);
  return ok;
}

//
// Writing XML
//

namespace {

// UTF-16 code units of UTF-8 text; the text is valid UTF-8.
std::vector<uint16_t> toUTF16(const std::string &text) {
  std::vector<uint16_t> units;

  for (size_t i = 0; i < text.size();) {
    const unsigned char lead = static_cast<unsigned char>(text[i]);
    unsigned code = lead;
    size_t length = 1;

    if (lead >= 0xf0) {
      code = lead & 0x07;
      length = 4;
    } else if (lead >= 0xe0) {
      code = lead & 0x0f;
      length = 3;
    } else if (lead >= 0xc0) {
      code = lead & 0x1f;
      length = 2;
    }

    for (size_t k = 1; k < length && i + k < text.size(); ++k)
      code = code << 6 | (static_cast<unsigned char>(text[i + k]) & 0x3f);

    i += length;

    if (code >= 0x10000) {
      code -= 0x10000;
      units.push_back(static_cast<uint16_t>(0xd800 | code >> 10));
      units.push_back(static_cast<uint16_t>(0xdc00 | (code & 0x3ff)));
    } else {
      units.push_back(static_cast<uint16_t>(code));
    }
  }

  return units;
}


// A carriage return is written as it is, as CoreFoundation does, and not as
// "&#13;" (measured with plutil of macOS 27). CoreFoundation and parse() keep
// it; other XML readers turn it into a line feed.
std::string escapeXML(const std::string &text) {
  std::string out;

  for (char c : text) {
    if (c == '&')
      out += "&amp;";
    else if (c == '<')
      out += "&lt;";
    else if (c == '>')
      out += "&gt;";
    else
      out += c;
  }

  return out;
}

// Data lines lose 8 of their 76 characters per level, and both the width and
// the indentation stop changing at level 8 (measured with plutil of macOS 27).
void writeData(const std::string &data, size_t level, std::string &out) {
  const size_t capped = std::min<size_t>(level, 8);
  const std::string indent(capped, '\t');
  const size_t width = 76 - 8 * capped;
  const std::string text = util::encodeBase64(data);

  for (size_t i = 0; i < text.size(); i += width)
    out += indent + text.substr(i, width) + "\n";
}

void writeValue(const Value &value, size_t level, std::string &out) {
  const std::string indent(level, '\t');

  switch (value.type) {
  case Value::NONE:
  case Value::STRING:
    out += indent + "<string>" + escapeXML(value.string) + "</string>\n";
    break;
  case Value::INTEGER:
    out += indent + "<integer>" + value.string + "</integer>\n";
    break;
  case Value::UID:
    // As CoreFoundation writes it, which has no element for a UID.
    out += indent + "<dict>\n" + indent + "\t<key>CF$UID</key>\n" + indent +
           "\t<integer>" + value.string + "</integer>\n" + indent +
           "</dict>\n";
    break;
  case Value::REAL:
    // CoreFoundation writes no sign for zero.
    out += indent + "<real>" +
           (value.string == "-0.0" ? std::string("0.0") : value.string) +
           "</real>\n";
    break;
  case Value::BOOLEAN:
    out += indent + (value.boolean ? "<true/>\n" : "<false/>\n");
    break;
  case Value::DATE:
    out += indent + "<date>" + value.string + "</date>\n";
    break;
  case Value::DATA:
    out += indent + "<data>\n";
    writeData(value.string, level, out);
    out += indent + "</data>\n";
    break;
  case Value::ARRAY:
    if (value.values.empty()) {
      out += indent + "<array/>\n";
      break;
    }

    out += indent + "<array>\n";

    for (const Value &element : value.values)
      writeValue(element, level + 1, out);

    out += indent + "</array>\n";
    break;
  case Value::DICT: {
    if (value.keys.empty()) {
      out += indent + "<dict/>\n";
      break;
    }

    // CoreFoundation sorts by UTF-16 code units, which differs from the order
    // of the UTF-8 bytes for characters above U+FFFF.
    std::vector<std::pair<std::vector<uint16_t>, size_t>> members;

    for (size_t i = 0; i < value.keys.size(); ++i)
      members.push_back(std::make_pair(toUTF16(value.keys[i]), i));

    std::stable_sort(members.begin(), members.end(),
                     [](const std::pair<std::vector<uint16_t>, size_t> &a,
                        const std::pair<std::vector<uint16_t>, size_t> &b) {
                       return a.first < b.first;
                     });

    out += indent + "<dict>\n";

    for (size_t i = 0; i < members.size(); ++i) {
      // The last member of a repeated key counts, as for the reader.
      if (i + 1 < members.size() && members[i + 1].first == members[i].first)
        continue;

      const size_t index = members[i].second;
      out += indent + "\t<key>" + escapeXML(value.keys[index]) + "</key>\n";
      writeValue(value.values[index], level + 1, out);
    }

    out += indent + "</dict>\n";
    break;
  }
  }
}

//
// Binary property lists
//

// The number of an integer or UID, a negative one in two's complement. Only
// "0x" selects base 16, so "010" is 10, as plutil of macOS 27 reads it. 0 for
// text that isInteger() does not accept.
uint64_t toInteger(const std::string &text) {
  if (!isInteger(text))
    return 0;

  const size_t sign = text[0] == '+' || text[0] == '-';
  const bool hex = !text.compare(sign, 2, "0x") || !text.compare(sign, 2, "0X");
  const uint64_t magnitude =
      strtoull(text.c_str() + sign, nullptr, hex ? 16 : 10);
  return text[0] == '-' ? 0 - magnitude : magnitude;
}

void appendBE(std::string &out, uint64_t value, size_t size) {
  for (size_t i = size; i > 0; --i)
    out += static_cast<char>(value >> (8 * (i - 1)) & 0xff);
}

// The size in bytes (1, 2, 4 or 8) of an unsigned number.
size_t getIntegerSize(uint64_t value) {
  if (value < 0x100)
    return 1;
  if (value < 0x10000)
    return 2;
  if (value < 0x100000000ull)
    return 4;
  return 8;
}

// The objects of a binary property list in the order of the file: each
// container comes before its members, a dictionary's keys before its
// values, as in CoreFoundation. Equal strings, numbers, booleans and dates
// are written once.
struct BinaryWriter {
  struct Object {
    const Value *value;
    const std::string *key; // a key of a dictionary instead of a value
    std::vector<size_t> refs;
  };

  std::vector<Object> objects;
  std::map<std::string, size_t> scalars; // the written bytes of each

  size_t add(const Value *value, const std::string *key) {
    const size_t index = objects.size();
    objects.push_back(Object{value, key, std::vector<size_t>()});

    // CoreFoundation does not share data objects (measured with plutil).
    if (key || (value->type != Value::ARRAY && value->type != Value::DICT &&
                value->type != Value::DATA && value->type != Value::UID)) {
      std::string bytes;
      writeObject(bytes, objects.back(), /*refSize=*/1);
      const auto added = scalars.insert(std::make_pair(bytes, index));

      if (!added.second) {
        objects.pop_back();
        return added.first->second;
      }

      return index;
    }

    if (value->type != Value::ARRAY && value->type != Value::DICT)
      return index;

    std::vector<size_t> refs;

    if (value->type == Value::ARRAY) {
      for (const Value &element : value->values)
        refs.push_back(add(&element, nullptr));
    } else {
      // The last member of a repeated key counts, as for XML.
      std::vector<size_t> members;

      for (size_t i = 0; i < value->keys.size(); ++i) {
        bool repeated = false;

        for (size_t k = i + 1; k < value->keys.size(); ++k)
          repeated = repeated || value->keys[k] == value->keys[i];

        if (!repeated)
          members.push_back(i);
      }

      for (size_t i : members)
        refs.push_back(add(nullptr, &value->keys[i]));

      for (size_t i : members)
        refs.push_back(add(&value->values[i], nullptr));
    }

    objects[index].refs = refs;
    return index;
  }

  static void writeMarker(std::string &out, unsigned type, size_t count) {
    if (count < 15) {
      out += static_cast<char>(type << 4 | count);
      return;
    }

    out += static_cast<char>(type << 4 | 0xf);
    const size_t size = getIntegerSize(count);
    out += static_cast<char>(0x10 | (size == 1   ? 0
                                     : size == 2 ? 1
                                     : size == 4 ? 2
                                                 : 3));
    appendBE(out, count, size);
  }

  static void writeString(std::string &out, const std::string &text) {
    bool ascii = true;

    for (char c : text)
      ascii = ascii && static_cast<unsigned char>(c) < 0x80;

    if (ascii) {
      writeMarker(out, 0x5, text.size());
      out += text;
      return;
    }

    const std::vector<uint16_t> units = toUTF16(text);
    writeMarker(out, 0x6, units.size());

    for (uint16_t unit : units)
      appendBE(out, unit, 2);
  }

  static void writeInteger(std::string &out, const std::string &text) {
    if (!text.empty() && text[0] == '-') {
      out += '\x13';
      appendBE(out, toInteger(text), 8);
      return;
    }

    const uint64_t number = toInteger(text);

    // CoreFoundation keeps numbers above the signed range in 16 bytes.
    if (number > 0x7fffffffffffffffull) {
      out += '\x14';
      appendBE(out, 0, 8);
      appendBE(out, number, 8);
      return;
    }

    const size_t size = getIntegerSize(number);
    out += static_cast<char>(0x10 | (size == 1   ? 0
                                     : size == 2 ? 1
                                     : size == 4 ? 2
                                                 : 3));
    appendBE(out, number, size);
  }

  static void writeDouble(std::string &out, unsigned marker, double number) {
    uint64_t bits;
    memcpy(&bits, &number, sizeof(bits));
    out += static_cast<char>(marker);
    appendBE(out, bits, 8);
  }

  void writeObject(std::string &out, const Object &object, size_t refSize) {
    if (object.key) {
      writeString(out, *object.key);
      return;
    }

    const Value &value = *object.value;

    switch (value.type) {
    case Value::NONE:
      out += '\x00';
      break;
    case Value::STRING:
      writeString(out, value.string);
      break;
    case Value::INTEGER:
      writeInteger(out, value.string);
      break;
    case Value::REAL:
      writeDouble(out, 0x23, strtod(value.string.c_str(), nullptr));
      break;
    case Value::DATE:
      writeDouble(out, 0x33, getDateSeconds(value));
      break;
    case Value::BOOLEAN:
      out += value.boolean ? '\x09' : '\x08';
      break;
    case Value::DATA:
      writeMarker(out, 0x4, value.string.size());
      out += value.string;
      break;
    case Value::UID: {
      const uint64_t number = toInteger(value.string);
      const size_t size = getIntegerSize(number);
      out += static_cast<char>(0x80 | (size - 1));
      appendBE(out, number, size);
      break;
    }
    case Value::ARRAY:
    case Value::DICT:
      writeMarker(out, value.type == Value::ARRAY ? 0xa : 0xd,
                  value.type == Value::ARRAY ? object.refs.size()
                                             : object.refs.size() / 2);

      for (size_t ref : object.refs)
        appendBE(out, ref, refSize);
      break;
    }
  }

  std::string write(const Value &root) {
    add(&root, nullptr);
    const size_t refSize = getIntegerSize(objects.size());
    std::string out = "bplist00";
    std::vector<uint64_t> offsets;

    for (const Object &object : objects) {
      offsets.push_back(out.size());
      writeObject(out, object, refSize);
    }

    const uint64_t tableOffset = out.size();
    const size_t offsetSize = getIntegerSize(tableOffset);

    for (uint64_t offset : offsets)
      appendBE(out, offset, offsetSize);

    out.append(6, '\0');
    out += static_cast<char>(offsetSize);
    out += static_cast<char>(refSize);
    appendBE(out, objects.size(), 8);
    appendBE(out, 0, 8);
    appendBE(out, tableOffset, 8);
    return out;
  }
};

} // unnamed namespace

bool normalizeDate(std::string &text) {
  double seconds;
  return parseDate(text, seconds) && formatDate(seconds, text);
}

double getDateSeconds(const Value &value) {
  // The text has no fraction of a second.
  std::string text;
  double seconds = value.seconds;

  if (!formatDate(seconds, text) || text != value.string) {
    seconds = 0;
    parseDate(value.string, seconds);
  }

  return seconds;
}

bool check(const Value &value, Format format, std::string &error) {
  switch (value.type) {
  case Value::NONE:
    error = "Invalid object in plist for property list format";
    return false;
  case Value::STRING:
    if (format == XML_FORMAT && value.string.find('\0') != std::string::npos) {
      error = "Invalid object in plist for property list format";
      return false;
    }
    break;
  case Value::INTEGER:
  case Value::UID:
    if (!isInteger(value.string)) {
      error = "Invalid number in plist";
      return false;
    }
    break;
  case Value::REAL:
    if (!isReal(value.string)) {
      error = "Invalid number in plist";
      return false;
    }
    break;
  case Value::DATE: {
    double seconds;

    if (!parseDate(value.string, seconds)) {
      error = "Invalid date in plist";
      return false;
    }
    break;
  }
  default:
    break;
  }

  for (size_t i = 0; i < value.keys.size(); ++i) {
    if (format == XML_FORMAT &&
        value.keys[i].find('\0') != std::string::npos) {
      error = "Invalid object in plist for property list format";
      return false;
    }
  }

  for (const Value &member : value.values) {
    if (!check(member, format, error))
      return false;
  }

  return true;
}

std::string writeXML(const Value &value) {
  std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                    "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
                    "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                    "<plist version=\"1.0\">\n";
  writeValue(value, 0, out);
  return out + "</plist>\n";
}

std::string writeBinary(const Value &value) {
  return BinaryWriter().write(value);
}

} // namespace plist
