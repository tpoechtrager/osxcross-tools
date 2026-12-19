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


// MD5 (common/crypto/md5.h), with the test suite of RFC 1321 and Python's
// hashlib as references.

#include <string>

#include "common/base/util/bytes.h"
#include "common/tests/harness/python.h"
#include "test-framework/test.h"
#include "common/crypto/md5.h"

namespace {

std::string hexMD5(const std::string &data) {
  return util::toHex(util::toBytes(crypto::md5(data)));
}

} // unnamed namespace

TEST("the test suite of RFC 1321") {
  CHECK_EQ(hexMD5(""), "d41d8cd98f00b204e9800998ecf8427e");
  CHECK_EQ(hexMD5("a"), "0cc175b9c0f1b6a831c399e269772661");
  CHECK_EQ(hexMD5("abc"), "900150983cd24fb0d6963f7d28e17f72");
  CHECK_EQ(hexMD5("message digest"), "f96b697d7cb7938d525a2f31aaf161d0");
  CHECK_EQ(hexMD5("abcdefghijklmnopqrstuvwxyz"),
           "c3fcd3d76192e4007dfb496cca67e13b");
  CHECK_EQ(hexMD5("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
                  "0123456789"),
           "d174ab98d277d9f5a5611c2c9f419d9f");
  CHECK_EQ(hexMD5("1234567890123456789012345678901234567890123456789012345"
                  "6789012345678901234567890"),
           "57edf4a22be3c955ac49da2e2107b67a");
}

TEST("lengths around the block size agree with hashlib") {
  std::string expected;
  std::string actual;

  for (size_t length = 50; length < 140; ++length) {
    actual += hexMD5(std::string(length, 'x')) + "\n";
  }

  expected = harness::runPython(
                 "import hashlib\n"
                 "for n in range(50, 140):\n"
                 "    print(hashlib.md5(b'x' * n).hexdigest())\n")
                 .out;
  CHECK_EQ(actual, expected);
}
