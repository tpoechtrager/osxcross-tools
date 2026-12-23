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

#include "common/tests/harness/openssl.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// The lines of "openssl asn1parse -i" without the offsets and lengths, with
// single spaces: "d=1 prim: INTEGER :07".
std::vector<std::string> asn1parse(const util::Bytes &data) {
  const std::string path = ut::tmpDir() + "/data.der";
  REQUIRE(ut::writeFile(path, util::toString(data)));
  const ut::RunResult result =
      harness::runOpenSSL({"asn1parse", "-inform", "DER", "-i", "-in", path});
  std::vector<std::string> lines;

  for (const std::string &line : ut::splitLines(result.out)) {
    const size_t depth = line.find("d=");
    size_t kind = line.find("cons:");

    if (kind == std::string::npos)
      kind = line.find("prim:");

    REQUIRE(depth != std::string::npos && kind != std::string::npos);
    const std::string raw = line.substr(depth, line.find(' ', depth) - depth) +
                            " " + line.substr(kind);
    std::string text;

    for (size_t i = 0; i < raw.size(); ++i) {
      if (raw[i] == ' ' && (text.empty() || text.back() == ' '))
        continue;

      text += raw[i];
    }

    while (!text.empty() && text.back() == ' ')
      text.pop_back();

    lines.push_back(text);
  }

  return lines;
}

util::Bytes hex(const std::string &text) {
  util::Bytes bytes;
  REQUIRE(util::fromHex(text, bytes));
  return bytes;
}

} // unnamed namespace

TEST("written DER as openssl asn1parse reads it") {
  util::Bytes big(200, 0x41);
  const util::Bytes data = der::sequence({
      der::boolean(true),
      der::integer(0),
      der::integer(127),
      der::integer(128),
      der::integer(-129),
      der::unsignedInteger(hex("00ff")),
      der::null(),
      der::oid("1.2.840.113549.1.7.2"),
      der::oid("2.999.1"),
      der::octetString(hex("0102")),
      der::utf8String("codesign"),
      der::time(0),
      der::time(2524608000), // 2050-01-01
      der::setOf({der::integer(2), der::integer(1)}),
      der::encode(der::contextTag(0, /*constructed=*/true),
                  {der::integer(5)}),
      der::octetString(big),
  });

  const std::vector<std::string> expected = {
      "d=0 cons: SEQUENCE",
      "d=1 prim: BOOLEAN :255",
      "d=1 prim: INTEGER :00",
      "d=1 prim: INTEGER :7F",
      "d=1 prim: INTEGER :80",
      "d=1 prim: INTEGER :-81",
      "d=1 prim: INTEGER :FF",
      "d=1 prim: NULL",
      "d=1 prim: OBJECT :pkcs7-signedData",
      "d=1 prim: OBJECT :2.999.1",
      "d=1 prim: OCTET STRING [HEX DUMP]:0102",
      "d=1 prim: UTF8STRING :codesign",
      "d=1 prim: UTCTIME :700101000000Z",
      "d=1 prim: GENERALIZEDTIME :20500101000000Z",
      "d=1 cons: SET",
      "d=2 prim: INTEGER :01",
      "d=2 prim: INTEGER :02",
      "d=1 cons: cont [ 0 ]",
      "d=2 prim: INTEGER :05",
      "d=1 prim: OCTET STRING :" + std::string(200, 'A'),
  };

  CHECK_EQ(asn1parse(data), expected);
}

TEST("a certificate of openssl, read element by element") {
  harness::requireOpenSSL3();
  harness::generateKey("ec:P-256", "key.pem");
  harness::runOpenSSL({"req", "-x509", "-new", "-key", "key.pem", "-out",
                       "cert.der", "-outform", "DER", "-subj",
                       "/CN=Test \xc3\xa4/O=Example", "-utf8", "-days", "10",
                       "-set_serial", "0x00f1e2d3c4b5a69788"});
  const std::string serial =
      harness::runOpenSSL({"x509", "-in", "cert.der", "-inform", "DER",
                           "-noout", "-serial", "-startdate"})
          .out;

  std::string file;
  REQUIRE(ut::readFile(ut::tmpDir() + "/cert.der", file));
  const util::Bytes data = util::toBytes(file);
  der::Reader top(data);
  der::Element certificate, tbs, element;
  REQUIRE(top.read(der::TagSequence, certificate));
  CHECK(top.atEnd());

  der::Reader fields(certificate);
  REQUIRE(fields.read(der::TagSequence, tbs));
  der::Reader tbsFields(tbs);
  bool present = false;
  REQUIRE(tbsFields.readOptional(der::contextTag(0, true), element, present));
  CHECK(present);

  REQUIRE(tbsFields.read(der::TagInteger, element));
  util::Bytes value;
  REQUIRE(der::parseUnsigned(element, value));
  CHECK_EQ(util::toHex(value), "f1e2d3c4b5a69788");
  CHECK_CONTAINS(serial, "serial=F1E2D3C4B5A69788");

  REQUIRE(tbsFields.read(der::TagSequence, element)); // signature algorithm
  der::Reader algorithm(element);
  REQUIRE(algorithm.read(der::TagOID, element));
  std::string oid;
  REQUIRE(der::parseOID(element, oid));
  CHECK_EQ(oid, "1.2.840.10045.4.3.2"); // ecdsa-with-SHA256

  REQUIRE(tbsFields.read(der::TagSequence, element)); // issuer
  der::Element rdn, attribute;
  der::Reader names(element);
  REQUIRE(names.read(der::TagSet, rdn));
  der::Reader rdnReader(rdn);
  REQUIRE(rdnReader.read(der::TagSequence, attribute));
  der::Reader attributeReader(attribute);
  REQUIRE(attributeReader.read(der::TagOID, element));
  REQUIRE(der::parseOID(element, oid));
  CHECK_EQ(oid, "2.5.4.3");
  REQUIRE(attributeReader.next(element));
  std::string text;
  REQUIRE(der::parseString(element, text));
  CHECK_EQ(text, "Test \xc3\xa4");

  REQUIRE(tbsFields.read(der::TagSequence, element)); // validity
  der::Reader validity(element);
  REQUIRE(validity.next(element));
  int64_t notBefore = 0;
  REQUIRE(der::parseTime(element, notBefore));
  // "notBefore=Dec  6 01:02:03 2026 GMT": check the year and the time of
  // day through the encoding written back.
  CHECK_CONTAINS(serial, "notBefore=");
  const util::Bytes again = der::time(notBefore);
  CHECK(again == element.getEncoding());
}

TEST("integers") {
  const int64_t values[] = {0, 1, -1, 127, 128, -128, -129, 255, 256,
                            0x7fffffffffffffffLL, -0x7fffffffffffffffLL - 1};

  for (int64_t value : values) {
    ut::Context context(std::to_string(value));
    const util::Bytes encoded = der::integer(value);
    der::Reader reader(encoded);
    der::Element element;
    REQUIRE(reader.next(element));
    int64_t read = 0;
    REQUIRE(der::parseInteger(element, read));
    CHECK_EQ(read, value);
  }

  CHECK_EQ(util::toHex(der::unsignedInteger(hex("000080"))), "0202" "0080");
  CHECK_EQ(util::toHex(der::unsignedInteger(util::Bytes())), "020100");

  der::Element element;
  util::Bytes value;
  const util::Bytes negative = hex("0201ff");
  der::Reader reader(negative);
  REQUIRE(reader.next(element));
  CHECK(!der::parseUnsigned(element, value));

  const util::Bytes padded = hex("0202007f");
  der::Reader paddedReader(padded);
  REQUIRE(paddedReader.next(element));
  CHECK(!der::parseUnsigned(element, value));
  int64_t number = 0;
  CHECK(!der::parseInteger(element, number));
}

TEST("encodings that are not DER") {
  const char *cases[] = {
      "30800201000000",    // indefinite length
      "3081020000",        // long form for a short length
      "308200020000",      // a length with a leading zero byte
      "0405010203",        // longer than the data
      "1f0100",            // a tag number above 30
      "04",                // no length
  };

  for (const char *text : cases) {
    ut::Context context(text);
    const util::Bytes data = hex(text);
    der::Reader reader(data);
    der::Element element;
    CHECK(!reader.next(element));
  }

  const util::Bytes oidData = hex("0603808001");
  der::Reader reader(oidData);
  der::Element element;
  REQUIRE(reader.next(element));
  std::string oid;
  CHECK(!der::parseOID(element, oid));
}

TEST("times") {
  der::Element element;
  int64_t seconds = 0;
  const util::Bytes utc = der::time(951782400); // 2000-02-29
  CHECK_EQ(util::toString(util::Bytes(utc.begin() + 2, utc.end())),
           "000229000000Z");
  der::Reader reader(utc);
  REQUIRE(reader.next(element));
  REQUIRE(der::parseTime(element, seconds));
  CHECK_EQ(seconds, 951782400);

  // A 13th month, and days that the month does not have.
  for (const char *text : {"001301000000Z", "010229000000Z", "260231000000Z",
                           "260431000000Z", "260100000000Z"}) {
    ut::Context context(text);
    const util::Bytes bad = util::toBytes(std::string("\x17\x0d") + text);
    der::Reader badReader(bad);
    REQUIRE(badReader.next(element));
    CHECK(!der::parseTime(element, seconds));
  }
}

TEST("valid and invalid OIDs") {
  for (const char *oid : {"1.2", "2.999.1", "1.2.840.113635.100.6.2.6",
                          "0.39"})
    CHECK(der::isValidOID(oid));

  for (const char *oid : {"", "1", "1.", ".1", "1..2", "3.1", "1.40",
                          "1.2.x", "1.2.-3", "1.1234567890123456789"})
    CHECK(!der::isValidOID(oid));
}

TEST("BER with indefinite lengths becomes DER") {
  // SEQUENCE (indefinite) { [0] (indefinite) { INTEGER 1 }, OCTET STRING
  // with a non-minimal length, EOC }, as X.690 8.1.3.6 allows it.
  const util::Bytes ber = {0x30, 0x80, 0xa0, 0x80, 0x02, 0x01, 0x01,
                           0x00, 0x00, 0x04, 0x81, 0x01, 0xaa, 0x00, 0x00};
  util::Bytes der;
  REQUIRE(der::convertBER(ber, der));
  CHECK_EQ(util::toHex(der), "3009a003020101048101aa");

  // DER stays as it is.
  util::Bytes again;
  REQUIRE(der::convertBER(der, again));
  CHECK(again == der);

  for (const util::Bytes &bad : std::vector<util::Bytes>{
           {0x30, 0x80, 0x02, 0x01, 0x01},       // no end-of-contents
           {0x04, 0x80, 0x00, 0x00},             // primitive, indefinite
           {0x30, 0x03, 0x02, 0x01},             // too short
           {0x30, 0x80, 0x00, 0x00, 0x00},       // data after it
           {0x30, 0x80, 0x02, 0x05, 0x01, 0x00}, // an element too long
       }) {
    ut::Context context(util::toHex(bad));
    CHECK(!der::convertBER(bad, der));
  }

  // Deep nesting stops.
  util::Bytes deep;

  for (int i = 0; i < 100; ++i) {
    deep.push_back(0x30);
    deep.push_back(0x80);
  }

  deep.insert(deep.end(), 200, 0);
  CHECK(!der::convertBER(deep, der));
}

TEST("OCTET STRINGs constructed from parts") {
  // 24 0a: 04 01 61, and 24 05: 04 01 62, 04 00.
  const util::Bytes data = {0x24, 0x0a, 0x04, 0x01, 0x61, 0x24,
                            0x05, 0x04, 0x01, 0x62, 0x04, 0x00};
  der::Reader reader(data);
  der::Element element;
  REQUIRE(reader.next(element));
  util::Bytes octets = {1};
  REQUIRE(der::readOctets(element, der::TagOctetString, octets));
  CHECK_EQ(util::toString(octets), "ab");
  CHECK(!der::readOctets(element, der::contextTag(0, false), octets));

  util::Bytes nested = der::octetString({0x61});

  for (int i = 0; i < 9; ++i) {
    ut::Context context(std::to_string(i));
    der::Reader parts(nested);
    REQUIRE(parts.next(element));
    CHECK(der::readOctets(element, der::TagOctetString, octets));
    nested = der::encode(der::TagOctetString | der::Constructed, nested);
  }

  der::Reader parts(nested);
  REQUIRE(parts.next(element));
  CHECK(!der::readOctets(element, der::TagOctetString, octets));
}
