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

#include "common/base/util/bytes.h"

#include "test-framework/test.h"

TEST("big-endian integers") {
  const uint8_t data[] = {0xfa, 0xde, 0x0c, 0xc0, 0x01, 0x02, 0x03, 0x04};
  CHECK_EQ(util::readBE16(data), 0xfadeu);
  CHECK_EQ(util::readBE32(data), 0xfade0cc0u);
  CHECK_EQ(util::readBE64(data), 0xfade0cc001020304ull);

  util::Bytes bytes;
  util::appendBE16(bytes, 0x0102);
  util::appendBE32(bytes, 0xfade0c02);
  util::appendBE64(bytes, 0x1122334455667788ull);
  CHECK_EQ(util::toHex(bytes), "0102fade0c021122334455667788");

  uint8_t buffer[8];
  util::writeBE64(buffer, 0x0102030405060708ull);
  CHECK_EQ(util::toHex(buffer, 8), "0102030405060708");
}

TEST("little-endian integers") {
  const uint8_t data[] = {0xcf, 0xfa, 0xed, 0xfe, 0x07, 0x00, 0x00, 0x01};
  CHECK_EQ(util::readLE16(data), 0xfacfu);
  CHECK_EQ(util::readLE32(data), 0xfeedfacfu);
  CHECK_EQ(util::readLE64(data), 0x01000007feedfacfull);

  uint8_t buffer[8];
  util::writeLE32(buffer, 0xfeedfacf);
  CHECK_EQ(util::toHex(buffer, 4), "cffaedfe");
  util::writeLE64(buffer, 0x0102030405060708ull);
  CHECK_EQ(util::toHex(buffer, 8), "0807060504030201");
}

TEST("hexadecimal text") {
  util::Bytes bytes;
  REQUIRE(util::fromHex("00fFa0", bytes));
  CHECK_EQ(util::toHex(bytes), "00ffa0");
  CHECK(util::fromHex("", bytes));
  CHECK(bytes.empty());

  bytes.assign(1, 7);
  CHECK(!util::fromHex("abc", bytes));
  CHECK(!util::fromHex("zz", bytes));
  CHECK(!util::fromHex("0x", bytes));
  // A failed conversion leaves the bytes as they were.
  CHECK_EQ(bytes.size(), 1u);
}

TEST("alignment") {
  CHECK_EQ(util::alignUp(0, 16), 0u);
  CHECK_EQ(util::alignUp(1, 16), 16u);
  CHECK_EQ(util::alignUp(16, 16), 16u);
  CHECK_EQ(util::alignUp(0x4001, 0x4000), 0x8000u);
}
