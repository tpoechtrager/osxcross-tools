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

#include "common/crypto/der/der.h"

#include <algorithm>

#include "common/base/util/text.h"

namespace der {

bool Reader::peekTag(uint8_t &tag) const {
  if (pos >= size)
    return false;

  tag = data[pos];
  return true;
}

bool Reader::next(Element &element) {
  if (size - pos < 2)
    return false;

  const uint8_t tag = data[pos];

  // Tag numbers of 31 and more need more bytes.
  if ((tag & 0x1f) == 0x1f)
    return false;

  size_t p = pos + 1;
  size_t length = data[p++];

  if (length & 0x80) {
    const size_t count = length & 0x7f;

    // 0x80 is the indefinite length of BER.
    if (count == 0 || count > sizeof(size_t) || size - p < count ||
        data[p] == 0)
      return false;

    length = 0;

    for (size_t i = 0; i < count; ++i)
      length = length << 8 | data[p++];

    if (length < 0x80)
      return false;
  }

  if (length > size - p)
    return false;

  element.tag = tag;
  element.content = data + p;
  element.size = length;
  element.encoding = data + pos;
  element.encodedSize = p + length - pos;
  pos = p + length;
  return true;
}

bool Reader::read(uint8_t tag, Element &element) {
  uint8_t actual;
  return peekTag(actual) && actual == tag && next(element);
}

bool Reader::readOptional(uint8_t tag, Element &element, bool &present) {
  uint8_t actual;
  present = peekTag(actual) && actual == tag;
  return !present || next(element);
}

namespace {

// Deeper nesting is not BER that codesign has to read.
constexpr int MaxBERDepth = 64;

// Appends the DER form of the BER element at data[pos] to 'out' and moves
// 'pos' behind it.
bool convertElement(const uint8_t *data, size_t end, size_t &pos,
                    util::Bytes &out, int depth) {
  if (depth > MaxBERDepth || end - pos < 2)
    return false;

  const size_t start = pos;
  const uint8_t tag = data[pos++];
  const uint8_t first = data[pos++];

  if ((tag & 0x1f) == 0x1f)
    return false;

  if (first == 0x80) {
    if (!(tag & Constructed))
      return false;

    util::Bytes content;

    while (end - pos < 2 || data[pos] != 0 || data[pos + 1] != 0) {
      if (!convertElement(data, end, pos, content, depth + 1))
        return false;
    }

    pos += 2;
    util::append(out, encode(tag, content));
    return true;
  }

  size_t length = first;

  if (first & 0x80) {
    const size_t count = first & 0x7f;

    if (count > sizeof(size_t) || end - pos < count)
      return false;

    length = 0;

    for (size_t i = 0; i < count; ++i)
      length = (length << 8) | data[pos++];
  }

  if (end - pos < length)
    return false;

  const size_t contentEnd = pos + length;

  if (tag & Constructed) {
    util::Bytes content;
    size_t inner = pos;

    while (inner < contentEnd) {
      if (!convertElement(data, contentEnd, inner, content, depth + 1))
        return false;
    }

    if (content.size() != length ||
        !std::equal(content.begin(), content.end(), data + pos)) {
      util::append(out, encode(tag, content));
      pos = contentEnd;
      return true;
    }
  }

  out.insert(out.end(), data + start, data + contentEnd);
  pos = contentEnd;
  return true;
}

} // unnamed namespace

bool convertBER(const util::Bytes &ber, util::Bytes &der) {
  util::Bytes out;
  size_t pos = 0;

  if (!convertElement(ber.data(), ber.size(), pos, out, 0) ||
      pos != ber.size())
    return false;

  der.swap(out);
  return true;
}

bool getBERLength(const util::Bytes &data, size_t &length) {
  util::Bytes out;
  size_t pos = 0;

  if (!convertElement(data.data(), data.size(), pos, out, 0))
    return false;

  length = pos;
  return true;
}

bool parseUnsigned(const Element &element, util::Bytes &value) {
  if (element.tag != TagInteger || element.size == 0 ||
      (element.content[0] & 0x80))
    return false;

  if (element.size > 1 && element.content[0] == 0 &&
      !(element.content[1] & 0x80))
    return false;

  const uint8_t *start = element.content;
  const uint8_t *end = element.content + element.size;

  while (start != end && *start == 0)
    ++start;

  value.assign(start, end);
  return true;
}

bool parseInteger(const Element &element, int64_t &value) {
  if (element.tag != TagInteger || element.size == 0 || element.size > 8)
    return false;

  if (element.size > 1 &&
      ((element.content[0] == 0 && !(element.content[1] & 0x80)) ||
       (element.content[0] == 0xff && (element.content[1] & 0x80))))
    return false;

  uint64_t bits = element.content[0] & 0x80 ? ~uint64_t(0) : 0;

  for (size_t i = 0; i < element.size; ++i)
    bits = bits << 8 | element.content[i];

  value = static_cast<int64_t>(bits);
  return true;
}

bool parseOID(const Element &element, std::string &oid) {
  if (element.tag != TagOID || element.size == 0)
    return false;

  std::string text;
  uint64_t arc = 0;
  bool first = true;

  for (size_t i = 0; i < element.size; ++i) {
    const uint8_t byte = element.content[i];

    if (arc == 0 && byte == 0x80)
      return false; // not minimal

    if (arc >> 56)
      return false;

    arc = arc << 7 | (byte & 0x7f);

    if (byte & 0x80) {
      if (i + 1 == element.size)
        return false;

      continue;
    }

    if (first) {
      const uint64_t top = arc < 80 ? arc / 40 : 2;
      text = std::to_string(top) + "." + std::to_string(arc - top * 40);
      first = false;
    } else {
      text += "." + std::to_string(arc);
    }

    arc = 0;
  }

  oid = text;
  return true;
}

namespace {

bool readDigits(const uint8_t *p, int count, int &value) {
  value = 0;

  for (int i = 0; i < count; ++i) {
    if (p[i] < '0' || p[i] > '9')
      return false;

    value = value * 10 + (p[i] - '0');
  }

  return true;
}

// Days since 1970-01-01 of a date in the proleptic Gregorian calendar
// (Howard Hinnant's days_from_civil).
int64_t daysFromCivil(int64_t year, unsigned month, unsigned day) {
  year -= month <= 2;
  const int64_t era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yearOfEra = static_cast<unsigned>(year - era * 400);
  const unsigned dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 +
                             day - 1;
  const unsigned dayOfEra =
      yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
  return era * 146097 + static_cast<int64_t>(dayOfEra) - 719468;
}

void civilFromDays(int64_t days, int64_t &year, unsigned &month,
                   unsigned &day) {
  days += 719468;
  const int64_t era = (days >= 0 ? days : days - 146096) / 146097;
  const unsigned dayOfEra = static_cast<unsigned>(days - era * 146097);
  const unsigned yearOfEra = (dayOfEra - dayOfEra / 1460 +
                              dayOfEra / 36524 - dayOfEra / 146096) / 365;
  const unsigned dayOfYear =
      dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
  const unsigned mp = (5 * dayOfYear + 2) / 153;
  day = dayOfYear - (153 * mp + 2) / 5 + 1;
  month = mp < 10 ? mp + 3 : mp - 9;
  year = static_cast<int64_t>(yearOfEra) + era * 400 + (month <= 2);
}

std::string twoDigits(unsigned value) {
  return std::string(1, static_cast<char>('0' + value / 10)) +
         static_cast<char>('0' + value % 10);
}

// Constructed OCTET STRINGs deeper than this are rejected.
const int MaxStringNesting = 8;

// 'depth' is the number of constructed strings around the element.
bool readOctetParts(const Element &element, uint8_t primitiveTag, int depth,
                    util::Bytes &octets) {
  if (element.tag == primitiveTag) {
    util::append(octets, element.getContent());
    return true;
  }

  if (element.tag != (primitiveTag | Constructed) || depth >= MaxStringNesting)
    return false;

  Reader reader(element);

  while (!reader.atEnd()) {
    Element part;

    if (!reader.next(part) ||
        !readOctetParts(part, TagOctetString, depth + 1, octets))
      return false;
  }

  return true;
}

} // unnamed namespace

bool readOctets(const Element &element, uint8_t primitiveTag,
                util::Bytes &octets) {
  util::Bytes result;

  if (!readOctetParts(element, primitiveTag, 0, result))
    return false;

  octets = result;
  return true;
}

bool parseTime(const Element &element, int64_t &seconds) {
  const bool utc = element.tag == TagUTCTime;
  const size_t yearDigits = utc ? 2 : 4;

  if ((!utc && element.tag != TagGeneralizedTime) ||
      element.size != yearDigits + 11 ||
      element.content[element.size - 1] != 'Z')
    return false;

  const uint8_t *p = element.content;
  int year, month, day, hour, minute, second;

  if (!readDigits(p, static_cast<int>(yearDigits), year) ||
      !readDigits(p + yearDigits, 2, month) ||
      !readDigits(p + yearDigits + 2, 2, day) ||
      !readDigits(p + yearDigits + 4, 2, hour) ||
      !readDigits(p + yearDigits + 6, 2, minute) ||
      !readDigits(p + yearDigits + 8, 2, second))
    return false;

  if (utc)
    year += year < 50 ? 2000 : 1900;

  if (month < 1 || month > 12 || day < 1 || day > 31 || hour > 23 ||
      minute > 59 || second > 60)
    return false;

  const int64_t days = daysFromCivil(year, static_cast<unsigned>(month),
                                     static_cast<unsigned>(day));
  int64_t realYear;
  unsigned realMonth, realDay;
  civilFromDays(days, realYear, realMonth, realDay);

  // February 31 would be a day in March.
  if (realDay != static_cast<unsigned>(day))
    return false;

  seconds = days * 86400 + hour * 3600 + minute * 60 + second;
  return true;
}

bool parseString(const Element &element, std::string &text) {
  const std::string raw(element.content, element.content + element.size);

  switch (element.tag) {
  case TagUTF8String:
  case TagPrintableString:
  case TagIA5String:
    text = raw;
    return true;
  case TagT61String:
    text.clear();

    for (unsigned char c : raw)
      util::appendUTF8(text, c);

    return true;
  case TagBMPString:
    if (raw.size() % 2)
      return false;

    text.clear();

    for (size_t i = 0; i < raw.size(); i += 2)
      util::appendUTF8(text, static_cast<unsigned char>(raw[i]) << 8 |
                                 static_cast<unsigned char>(raw[i + 1]));

    return true;
  default:
    return false;
  }
}

util::Bytes encode(uint8_t tag, const util::Bytes &content) {
  const size_t length = content.size();
  // Reserved at once: GCC 16 at -O2 warns about growing a vector of one
  // byte here (-Warray-bounds, a false positive).
  util::Bytes out;
  out.reserve(length + 10);
  out.push_back(tag);

  if (length < 0x80) {
    out.push_back(static_cast<uint8_t>(length));
  } else {
    util::Bytes digits;

    for (size_t v = length; v; v >>= 8)
      digits.insert(digits.begin(), static_cast<uint8_t>(v));

    out.push_back(static_cast<uint8_t>(0x80 | digits.size()));
    util::append(out, digits);
  }

  util::append(out, content);
  return out;
}

util::Bytes encode(uint8_t tag, std::initializer_list<util::Bytes> parts) {
  util::Bytes content;

  for (const util::Bytes &part : parts)
    util::append(content, part);

  return encode(tag, content);
}

util::Bytes sequence(std::initializer_list<util::Bytes> parts) {
  return encode(TagSequence, parts);
}

util::Bytes sequence(const std::vector<util::Bytes> &parts) {
  util::Bytes content;

  for (const util::Bytes &part : parts)
    util::append(content, part);

  return encode(TagSequence, content);
}

util::Bytes setOf(std::vector<util::Bytes> elements) {
  std::sort(elements.begin(), elements.end());
  util::Bytes content;

  for (const util::Bytes &element : elements)
    util::append(content, element);

  return encode(TagSet, content);
}

util::Bytes boolean(bool value) {
  return encode(TagBoolean, util::Bytes(1, value ? 0xff : 0));
}

util::Bytes integer(int64_t value) {
  util::Bytes content;
  const uint64_t bits = static_cast<uint64_t>(value);

  for (int shift = 56; shift >= 0; shift -= 8)
    content.push_back(static_cast<uint8_t>(bits >> shift));

  // The shortest two's complement.
  while (content.size() > 1 &&
         ((content[0] == 0 && !(content[1] & 0x80)) ||
          (content[0] == 0xff && (content[1] & 0x80))))
    content.erase(content.begin());

  return encode(TagInteger, content);
}

util::Bytes unsignedInteger(const util::Bytes &value) {
  size_t start = 0;

  while (start < value.size() && value[start] == 0)
    ++start;

  util::Bytes content(value.begin() + static_cast<ptrdiff_t>(start),
                      value.end());

  if (content.empty() || (content[0] & 0x80))
    content.insert(content.begin(), 0);

  return encode(TagInteger, content);
}

util::Bytes null() { return encode(TagNull, util::Bytes()); }

util::Bytes oid(const std::string &dotted) {
  std::vector<uint64_t> arcs;
  size_t start = 0;

  while (start <= dotted.size()) {
    size_t dot = dotted.find('.', start);

    if (dot == std::string::npos)
      dot = dotted.size();

    arcs.push_back(std::stoull(dotted.substr(start, dot - start)));
    start = dot + 1;
  }

  util::Bytes content;

  for (size_t i = 1; i < arcs.size(); ++i) {
    uint64_t arc = i == 1 ? arcs[0] * 40 + arcs[1] : arcs[i];
    util::Bytes digits(1, static_cast<uint8_t>(arc & 0x7f));

    while (arc >>= 7)
      digits.insert(digits.begin(), static_cast<uint8_t>(0x80 | (arc & 0x7f)));

    util::append(content, digits);
  }

  return encode(TagOID, content);
}

bool isValidOID(const std::string &dotted) {
  std::vector<std::string> arcs;
  size_t start = 0;

  while (start <= dotted.size()) {
    size_t dot = dotted.find('.', start);

    if (dot == std::string::npos)
      dot = dotted.size();

    const std::string arc = dotted.substr(start, dot - start);

    // 18 digits always fit into 64 bits, also with the first two arcs
    // combined.
    if (arc.empty() || arc.size() > 18 ||
        arc.find_first_not_of("0123456789") != std::string::npos)
      return false;

    arcs.push_back(arc);
    start = dot + 1;
  }

  return arcs.size() >= 2 && arcs[0].size() == 1 && arcs[0][0] <= '2' &&
         (arcs[0][0] == '2' || std::stoull(arcs[1]) < 40);
}

util::Bytes octetString(const util::Bytes &bytes) {
  return encode(TagOctetString, bytes);
}

util::Bytes utf8String(const std::string &text) {
  return encode(TagUTF8String, util::toBytes(text));
}

util::Bytes time(int64_t seconds) {
  int64_t days = seconds / 86400;
  int64_t rest = seconds % 86400;

  if (rest < 0) {
    rest += 86400;
    --days;
  }

  int64_t year;
  unsigned month, day;
  civilFromDays(days, year, month, day);
  const bool utc = year >= 1950 && year < 2050;
  std::string text = utc ? twoDigits(static_cast<unsigned>(year % 100))
                         : std::to_string(year);
  text += twoDigits(month) + twoDigits(day) +
          twoDigits(static_cast<unsigned>(rest / 3600)) +
          twoDigits(static_cast<unsigned>(rest / 60 % 60)) +
          twoDigits(static_cast<unsigned>(rest % 60)) + "Z";
  return encode(utc ? TagUTCTime : TagGeneralizedTime, util::toBytes(text));
}

} // namespace der
