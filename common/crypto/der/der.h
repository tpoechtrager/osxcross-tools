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

#ifndef OSXCROSS_COMMON_CRYPTO_DER_DER_H
#define OSXCROSS_COMMON_CRYPTO_DER_DER_H

// Reading and writing ASN.1 in the Distinguished Encoding Rules (X.690),
// for the DER entitlements, X.509 certificates, keys and CMS. Only tags of
// one byte (tag numbers below 31) are supported; that covers all formats
// that codesign uses.

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"

namespace der {

constexpr uint8_t TagBoolean = 0x01;
constexpr uint8_t TagInteger = 0x02;
constexpr uint8_t TagBitString = 0x03;
constexpr uint8_t TagOctetString = 0x04;
constexpr uint8_t TagNull = 0x05;
constexpr uint8_t TagOID = 0x06;
constexpr uint8_t TagUTF8String = 0x0c;
constexpr uint8_t TagPrintableString = 0x13;
constexpr uint8_t TagT61String = 0x14;
constexpr uint8_t TagIA5String = 0x16;
constexpr uint8_t TagUTCTime = 0x17;
constexpr uint8_t TagGeneralizedTime = 0x18;
constexpr uint8_t TagBMPString = 0x1e;
constexpr uint8_t TagSequence = 0x30;
constexpr uint8_t TagSet = 0x31;

constexpr uint8_t ClassApplication = 0x40;
constexpr uint8_t ClassContext = 0x80;
constexpr uint8_t Constructed = 0x20;

// [n] with the context class, constructed (EXPLICIT tags and constructed
// IMPLICIT ones) or primitive.
inline uint8_t contextTag(unsigned number, bool constructed) {
  return static_cast<uint8_t>(ClassContext | (constructed ? Constructed : 0) |
                              number);
}

// One element: its tag, its content, and the whole encoding.
struct Element {
  Element() : tag(0), content(nullptr), size(0), encoding(nullptr),
              encodedSize(0) {}

  uint8_t tag;
  const uint8_t *content;
  size_t size;
  const uint8_t *encoding; // the tag, the length and the content
  size_t encodedSize;

  util::Bytes getContent() const {
    return util::Bytes(content, content + size);
  }
  util::Bytes getEncoding() const {
    return util::Bytes(encoding, encoding + encodedSize);
  }
};

// Reads the elements one after the other. The data must outlive the
// reader and the elements. Every method fails for indefinite or
// non-minimal lengths and for elements that do not fit.
class Reader {
public:
  Reader(const uint8_t *data, size_t size)
      : data(data), size(size), pos(0) {}
  explicit Reader(const util::Bytes &bytes)
      : data(bytes.data()), size(bytes.size()), pos(0) {}
  // The content of a constructed element.
  explicit Reader(const Element &element)
      : data(element.content), size(element.size), pos(0) {}

  bool atEnd() const { return pos == size; }

  // The tag of the next element; false at the end.
  bool peekTag(uint8_t &tag) const;

  bool next(Element &element);

  // Reads the next element and fails unless it has this tag.
  bool read(uint8_t tag, Element &element);

  // Reads the next element only if it has this tag.
  bool readOptional(uint8_t tag, Element &element, bool &present);

private:
  const uint8_t *data;
  size_t size;
  size_t pos;
};

// Rewrites BER with indefinite lengths, as Apple's codesign writes its CMS
// signatures, with definite ones. Elements without an indefinite length
// inside keep their bytes. Fails for data that is not one complete
// element.
bool convertBER(const util::Bytes &ber, util::Bytes &der);

// The length of the first element of 'data', which may have indefinite
// lengths inside, as Apple's tools write CMS signatures. Fails for data
// that does not start with a complete element; bytes after it are not
// looked at.
bool getBERLength(const util::Bytes &data, size_t &length);

// The value of an INTEGER as an unsigned big-endian number without leading
// zeros (empty for 0). Fails for negative numbers and non-minimal
// encodings.
bool parseUnsigned(const Element &element, util::Bytes &value);

// The value of an INTEGER that fits into 64 bits.
bool parseInteger(const Element &element, int64_t &value);

// An OBJECT IDENTIFIER in dotted form: "1.2.840.113549.1.7.2".
bool parseOID(const Element &element, std::string &oid);

// The content of an OCTET STRING or of an IMPLICIT one with 'primitiveTag',
// also when it is constructed from parts (BER). Fails for more than 8
// nested constructed strings.
bool readOctets(const Element &element, uint8_t primitiveTag,
                util::Bytes &octets);

// UTCTime ("YYMMDDHHMMSSZ") or GeneralizedTime ("YYYYMMDDHHMMSSZ") as
// seconds since 1970 in UTC.
bool parseTime(const Element &element, int64_t &seconds);

// The text of the string types that certificates use (UTF8String,
// PrintableString, IA5String, T61String as Latin-1, BMPString as UTF-16).
bool parseString(const Element &element, std::string &text);

// Writing. Each function returns a complete encoding.
util::Bytes encode(uint8_t tag, const util::Bytes &content);
util::Bytes encode(uint8_t tag, std::initializer_list<util::Bytes> parts);
util::Bytes sequence(std::initializer_list<util::Bytes> parts);
util::Bytes sequence(const std::vector<util::Bytes> &parts);
// A SET OF: the elements sorted by their encodings, as DER requires.
util::Bytes setOf(std::vector<util::Bytes> elements);
util::Bytes boolean(bool value);
util::Bytes integer(int64_t value);
// An unsigned big-endian number; leading zeros are allowed.
util::Bytes unsignedInteger(const util::Bytes &value);
util::Bytes null();
// 'dotted' must be valid (isValidOID()).
util::Bytes oid(const std::string &dotted);

// Two or more arcs of decimal digits that fit into 64 bits, the first one
// 0, 1 or 2, the second one below 40 unless the first one is 2.
bool isValidOID(const std::string &dotted);
util::Bytes octetString(const util::Bytes &bytes);
util::Bytes utf8String(const std::string &text);
// UTCTime for the years 1950 to 2049, GeneralizedTime otherwise (RFC 5280,
// 4.1.2.5).
util::Bytes time(int64_t seconds);

} // namespace der

#endif // OSXCROSS_COMMON_CRYPTO_DER_DER_H
