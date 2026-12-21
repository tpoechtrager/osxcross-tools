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

// libFuzzer target for codesign/signature/xcode (see fuzz.cpp for the
// others): the check of the signature of Xcode.app, which xc-sdk-gen makes
// for the disk images of Xcode 4.3 to 7.3.1. Errors in the input are fine;
// crashes, hangs, sanitizer reports and a result that breaks the contract
// are not.
//
// The input is
//
//   mode, now, n1, n2, n3, n4, the four parts, then the intermediate
//
// with the mode in one byte, 'now' (seconds since 1970) in four bytes and
// the lengths of the parts in three bytes each, all big endian. The parts are
// the Xcode executable, its Info.plist, its CodeResources and the root
// certificate (DER) that ends the chain. What follows them is the DER of the
// intermediate certificate whose SHA-256 the chain must have; without the
// bit 0 of the mode, Apple's intermediate is required (which only a
// signature of Apple can pass).

#include <cstddef>
#include <cstdint>
#include <string>

#include "common/codesign/signature/xcode.h"
#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"

namespace {

const size_t HeaderSize = 17;

size_t readBE24(const uint8_t *p) {
  return (static_cast<size_t>(p[0]) << 16) | (static_cast<size_t>(p[1]) << 8) |
         p[2];
}

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size < HeaderSize)
    return 0;

  const uint8_t mode = data[0];
  const int64_t now = (static_cast<int64_t>(data[1]) << 24) |
                      (static_cast<int64_t>(data[2]) << 16) |
                      (static_cast<int64_t>(data[3]) << 8) | data[4];
  size_t position = HeaderSize;
  util::Bytes parts[4];

  for (int i = 0; i < 4; ++i) {
    const size_t length = readBE24(data + 5 + 3 * i);

    if (length > size - position)
      return 0;

    parts[i].assign(data + position, data + position + length);
    position += length;
  }

  const util::Bytes intermediate(data + position, data + size);
  signature::XcodeSignatureResult result;
  std::string error;
  const bool ok = (mode & 1)
      ? signature::verifyXcodeSignature(
            parts[0], parts[1], parts[2], parts[3], now, result, error,
            util::toHex(crypto::hash(crypto::SHA256, intermediate)))
      : signature::verifyXcodeSignature(parts[0], parts[1], parts[2],
                                        parts[3], now, result, error);

  if (!ok) {
    if (error.empty())
      __builtin_trap();

    return 0;
  }

  const std::string &version = result.version;

  if (result.signer != "Software Signing" || result.issuer.empty() ||
      result.now != now || version.empty() || version.front() == '.' ||
      version.back() == '.' || version.find("..") != std::string::npos ||
      version.find_first_not_of("0123456789.") != std::string::npos)
    __builtin_trap();

  return 0;
}
