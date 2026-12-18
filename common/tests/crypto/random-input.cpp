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

#include "common/tests/crypto/random-input.h"

#include <cstdlib>

namespace randominput {

namespace {

unsigned long readNumber(const char *name, unsigned long defaultValue) {
  const char *value = getenv(name);
  return value && *value ? std::strtoul(value, nullptr, 10) : defaultValue;
}

} // unnamed namespace

unsigned long rounds() {
  return readNumber("OSXCROSS_TOOLS_TEST_CRYPTO_ROUNDS", 1);
}

std::mt19937 makeRandom(unsigned salt) {
  std::seed_seq seed{
      static_cast<unsigned>(readNumber("OSXCROSS_TOOLS_TEST_CRYPTO_SEED", 1)),
      salt};
  return std::mt19937(seed);
}

util::Bytes randomBytes(std::mt19937 &random, size_t size) {
  util::Bytes bytes(size);

  for (uint8_t &byte : bytes)
    byte = static_cast<uint8_t>(random());

  return bytes;
}

} // namespace randominput
