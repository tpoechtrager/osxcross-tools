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
#include "common/formats/compress/adc.h"
#include "test-framework/test.h"

// ADC streams made by hand at the exact limits: a copy that reaches back to
// the first byte and one that reaches one byte too far, a literal that ends at
// the end of the input and one that needs one more byte, and output that fills
// the buffer exactly.

namespace {

typedef std::vector<uint8_t> Bytes;

bool decode(const Bytes &in, size_t capacity, Bytes &out, std::string &error) {
  out.assign(capacity, 0);
  size_t size = 0;
  const bool ok = compress::decodeAdc(in.data(), in.size(), out.data(),
                                      out.size(), size, error);
  out.resize(size);
  return ok;
}

// A literal of the bytes (at most 128).
Bytes literal(const std::string &bytes) {
  Bytes out(1, static_cast<uint8_t>(0x80 | (bytes.size() - 1)));
  out.insert(out.end(), bytes.begin(), bytes.end());
  return out;
}

// A copy of 'length' (4 to 67) bytes from 'distance' (1 to 65536) back, in the
// form with a 16-bit distance.
Bytes longCopy(size_t length, size_t distance) {
  Bytes out;
  out.push_back(static_cast<uint8_t>(0x40 | (length - 4)));
  out.push_back(static_cast<uint8_t>((distance - 1) >> 8));
  out.push_back(static_cast<uint8_t>(distance - 1));
  return out;
}

// A copy of 'length' (3 to 18) bytes from 'distance' (1 to 1024) back.
Bytes shortCopy(size_t length, size_t distance) {
  Bytes out;
  out.push_back(static_cast<uint8_t>(((length - 3) << 2) |
                                     ((distance - 1) >> 8)));
  out.push_back(static_cast<uint8_t>(distance - 1));
  return out;
}

void append(Bytes &a, const Bytes &b) { a.insert(a.end(), b.begin(), b.end()); }

} // unnamed namespace

TEST("adc: a copy may reach back to the first byte, not one byte further") {
  Bytes input = literal("abc");
  append(input, longCopy(4, 3));
  Bytes out;
  std::string error;
  REQUIRE(decode(input, 100, out, error));
  CHECK_EQ(std::string(out.begin(), out.end()), "abcabca");

  input = literal("abc");
  append(input, longCopy(4, 4));
  CHECK(!decode(input, 100, out, error));
  CHECK_CONTAINS(error, "corrupt");

  input = literal("abc");
  append(input, shortCopy(3, 3));
  REQUIRE(decode(input, 100, out, error));
  CHECK_EQ(std::string(out.begin(), out.end()), "abcabc");

  input = literal("abc");
  append(input, shortCopy(3, 4));
  CHECK(!decode(input, 100, out, error));
  CHECK_CONTAINS(error, "corrupt");

  // A copy at the start of the output has nothing to copy.
  input = longCopy(4, 1);
  CHECK(!decode(input, 100, out, error));
  CHECK_CONTAINS(error, "corrupt");
}

TEST("adc: a literal that needs one more byte than there is") {
  Bytes input = literal("abcde");
  Bytes out;
  std::string error;
  REQUIRE(decode(input, 100, out, error));
  CHECK_EQ(std::string(out.begin(), out.end()), "abcde");

  input.pop_back();
  CHECK(!decode(input, 100, out, error));
  CHECK_CONTAINS(error, "truncated");

  // The same for the copies: a control byte without its distance.
  Bytes copy = literal("abc");
  copy.push_back(0x40);
  copy.push_back(0x00);
  CHECK(!decode(copy, 100, out, error));
  CHECK_CONTAINS(error, "truncated");
  Bytes shortOne = literal("abc");
  shortOne.push_back(0x04);
  CHECK(!decode(shortOne, 100, out, error));
  CHECK_CONTAINS(error, "truncated");
}

TEST("adc: the output buffer may be filled exactly, not exceeded") {
  Bytes input = literal("abc");
  append(input, longCopy(4, 3));
  Bytes out;
  std::string error;
  REQUIRE(decode(input, 7, out, error));
  CHECK_EQ(out.size(), 7u);
  CHECK(!decode(input, 6, out, error));
  CHECK_CONTAINS(error, "too large");

  Bytes lit = literal("abcdef");
  REQUIRE(decode(lit, 6, out, error));
  CHECK(!decode(lit, 5, out, error));
  CHECK_CONTAINS(error, "too large");
}
