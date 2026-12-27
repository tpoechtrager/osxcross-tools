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

// The UDIF trailer (base/udif/trailer.h). The values are written at the offsets
// that Apple's UDIFFileHeader has, by number and not through the constants of
// the code under test.

#include <algorithm>
#include <vector>

#include "common/base/udif/trailer.h"
#include "test-framework/test.h"

namespace {

// A trailer in which each field has a value of its own; the numbers are
// the bytes of the field in big-endian order.
std::vector<uint8_t> makeTrailer() {
  std::vector<uint8_t> trailer(512, 0);
  const uint8_t magic[] = {'k', 'o', 'l', 'y'};
  const uint8_t version[] = {0, 0, 0, 4};
  const uint8_t dataOffset[] = {0, 0, 0, 0, 0, 0, 1, 2};
  const uint8_t dataLength[] = {0, 0, 0, 1, 2, 3, 4, 5};
  const uint8_t xmlOffset[] = {0x80, 0, 0, 0, 0, 0, 0, 9};
  const uint8_t xmlLength[] = {0, 0, 0, 0, 0, 0, 0xff, 0xfe};
  const uint8_t signatureOffset[] = {0, 0, 0, 0, 0xaa, 0xbb, 0xcc, 0xdd};
  const uint8_t signatureLength[] = {0, 0, 0, 0, 0, 0, 0x12, 0x34};
  std::copy(magic, magic + 4, trailer.begin());
  std::copy(version, version + 4, trailer.begin() + 4);
  std::copy(dataOffset, dataOffset + 8, trailer.begin() + 24);
  std::copy(dataLength, dataLength + 8, trailer.begin() + 32);
  std::copy(xmlOffset, xmlOffset + 8, trailer.begin() + 216);
  std::copy(xmlLength, xmlLength + 8, trailer.begin() + 224);
  std::copy(signatureOffset, signatureOffset + 8, trailer.begin() + 296);
  std::copy(signatureLength, signatureLength + 8, trailer.begin() + 304);
  return trailer;
}

} // unnamed namespace

TEST("the fields are read from the offsets of the UDIF header") {
  const std::vector<uint8_t> trailer = makeTrailer();
  const uint8_t *t = trailer.data();
  CHECK(udif::hasMagic(t));
  CHECK_EQ(udif::getVersion(t), 4u);
  CHECK_EQ(udif::getDataForkOffset(t), 0x102u);
  CHECK_EQ(udif::getDataForkLength(t), 0x0000000102030405ull);
  CHECK_EQ(udif::getXmlOffset(t), 0x8000000000000009ull);
  CHECK_EQ(udif::getXmlLength(t), 0xfffeu);
  CHECK_EQ(udif::getSignatureOffset(t), 0xaabbccddu);
  CHECK_EQ(udif::getSignatureLength(t), 0x1234u);
}

TEST("the constants name the offsets of the fields") {
  CHECK_EQ(udif::TrailerSize, 512u);
  CHECK_EQ(udif::VersionField, 4u);
  CHECK_EQ(udif::DataForkOffsetField, 24u);
  CHECK_EQ(udif::DataForkLengthField, 32u);
  CHECK_EQ(udif::XmlOffsetField, 216u);
  CHECK_EQ(udif::XmlLengthField, 224u);
  CHECK_EQ(udif::SignatureOffsetField, 296u);
  CHECK_EQ(udif::SignatureLengthField, 304u);
}

TEST("the magic is the four bytes koly") {
  std::vector<uint8_t> trailer = makeTrailer();
  CHECK(udif::hasMagic(trailer.data()));
  trailer[3] = 'z';
  CHECK(!udif::hasMagic(trailer.data()));
  trailer[3] = 'y';
  trailer[0] = 'K';
  CHECK(!udif::hasMagic(trailer.data()));

  // Only four bytes are needed.
  const uint8_t four[] = {'k', 'o', 'l', 'y'};
  CHECK(udif::hasMagic(four));
}

TEST("the signature fields are written and leave the rest alone") {
  std::vector<uint8_t> trailer = makeTrailer();
  const std::vector<uint8_t> before = trailer;
  udif::setSignatureOffset(trailer.data(), 0x0102030405060708ull);
  udif::setSignatureLength(trailer.data(), 0x1112131415161718ull);

  CHECK_EQ(udif::getSignatureOffset(trailer.data()), 0x0102030405060708ull);
  CHECK_EQ(udif::getSignatureLength(trailer.data()), 0x1112131415161718ull);

  // Big-endian bytes at 296 and 304, nothing else changed.
  const uint8_t expectedOffset[] = {1, 2, 3, 4, 5, 6, 7, 8};
  const uint8_t expectedLength[] = {0x11, 0x12, 0x13, 0x14,
                                    0x15, 0x16, 0x17, 0x18};
  for (size_t i = 0; i < trailer.size(); i++) {
    if (i >= 296 && i < 304)
      CHECK_EQ(trailer[i], expectedOffset[i - 296]);
    else if (i >= 304 && i < 312)
      CHECK_EQ(trailer[i], expectedLength[i - 304]);
    else
      CHECK_EQ(trailer[i], before[i]);
  }
}

// The expected bytes are those of Apple's images: see the fields in
// UDIFFileHeader.
TEST("a new trailer has the fields that are set and zeros elsewhere") {
  std::vector<uint8_t> trailer(512, 0xee);
  uint8_t *t = trailer.data();
  udif::initialize(t);
  udif::setDataForkOffset(t, 0);
  udif::setDataForkLength(t, 0x0102);
  udif::setXmlOffset(t, 0x0102);
  udif::setXmlLength(t, 0x0304);
  udif::setChecksumCRC32(t, udif::MasterChecksumField, 0xa1b2c3d4);
  udif::setImageVariant(t, 2);
  udif::setSectorCount(t, 0x0506);

  std::vector<uint8_t> expected(512, 0);
  const uint8_t head[] = {'k', 'o', 'l', 'y', 0, 0, 0, 4, 0, 0, 2, 0,
                          0,   0,   0,   1};
  std::copy(head, head + sizeof(head), expected.begin());
  expected[38] = 1;
  expected[39] = 2;
  expected[222] = 1;
  expected[223] = 2;
  expected[230] = 3;
  expected[231] = 4;
  const uint8_t checksum[] = {0, 0, 0, 2, 0, 0, 0, 32, 0xa1, 0xb2, 0xc3, 0xd4};
  std::copy(checksum, checksum + sizeof(checksum), expected.begin() + 352);
  expected[491] = 2;
  expected[498] = 5;
  expected[499] = 6;
  CHECK(trailer == expected);

  CHECK_EQ(udif::getImageVariant(t), 2u);
  CHECK_EQ(udif::getSectorCount(t), 0x0506u);
  const udif::Checksum master =
      udif::getChecksum(t, udif::MasterChecksumField);
  CHECK_EQ(master.type, udif::ChecksumCRC32);
  CHECK_EQ(master.bits, 32u);
  CHECK_EQ(master.value, 0xa1b2c3d4u);
  CHECK_EQ(udif::getChecksum(t, udif::DataChecksumField).type, 0u);
}
