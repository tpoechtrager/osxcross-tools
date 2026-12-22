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

// libFuzzer target for archive/aea (see fuzz.cpp for the others). Errors in
// the input are fine; crashes, hangs and sanitizer reports are not.
//
// A file of profile 0 is also checked against a trust anchor taken from the
// input, so that the MACs of the headers and the segments are reached: the
// certificate chain of the signature is leaf, issuer and anchor in PEM, the
// anchor is the trusted root and the issuer is the intermediate. The time is
// the start of the leaf's validity, and a second after its end.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "common/crypto/crypto.h"
#include "common/crypto/x509/x509.h"
#include "common/formats/archive/aea-signature.h"
#include "common/formats/archive/aea.h"
#include "common/formats/archive/source.h"

namespace {

// Reads the PEM blocks that follow the first "-----BEGIN" in the input.
bool trustOfInput(const uint8_t *data, size_t size,
                  archive::AeaTrust &trust, int64_t &leafStart,
                  int64_t &leafEnd) {
  static const char Begin[] = "-----BEGIN CERTIFICATE-----";
  const uint8_t *begin = std::search(data, data + size, Begin,
                                     Begin + sizeof(Begin) - 1);

  if (begin == data + size)
    return false;

  std::vector<std::pair<std::string, util::Bytes>> blocks;
  std::string error;

  if (!x509::parsePEM(std::string(begin, data + size), blocks, error) ||
      blocks.size() < 3)
    return false;

  x509::Certificate leaf;

  if (!x509::parseCertificate(blocks[0].second, leaf, error))
    return false;

  trust.root = blocks[2].second;
  trust.intermediate = util::toHex(
      crypto::hash(crypto::SHA256, blocks[1].second));
  leafStart = leaf.notBefore;
  leafEnd = leaf.notAfter;
  return true;
}

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  archive::MemorySource source(data, size);
  archive::AeaInfo info;
  std::vector<archive::AeaSegment> segments;
  std::string error;

  std::string signature;
  archive::listAeaSegments(source, info, segments, error, &signature);

  archive::AeaTrust trust;
  int64_t from = 0, until = 0;

  if (trustOfInput(data, size, trust, from, until)) {
    for (int64_t time : {from + 1, until < INT64_MAX ? until + 1 : until}) {
      trust.time = time;

      // A file that passes has its segments decoded with the MACs checked.
      if (!archive::listSignedAeaSegments(source, info, segments, error,
                                          signature, trust))
        continue;

      for (const archive::AeaSegment &segment : segments) {
        if (segment.size > (64u << 10) ||
            segment.offset + segment.storedSize > size)
          continue;

        if (!archive::checkAeaMac(segment, data + segment.offset))
          continue;

        std::vector<uint8_t> out(static_cast<size_t>(segment.size));
        archive::decodeAeaSegment(segment, data + segment.offset, out.data(),
                                  true, error);
      }
    }
  }

  if (!archive::listAeaSegments(source, info, segments, error))
    return 0;

  uint64_t start = 0;

  for (const archive::AeaSegment &segment : segments) {
    if (segment.start != start ||
        segment.offset + segment.storedSize > size ||
        segment.size > info.segmentSize)
      __builtin_trap();

    start += segment.size;

    // Segments of up to 4 MiB are decoded, so that the fuzzer does not ask
    // for gigabytes.
    if (segment.size > (4u << 20))
      continue;

    std::vector<uint8_t> out(static_cast<size_t>(segment.size));
    archive::decodeAeaSegment(segment, data + segment.offset, out.data(),
                              (segment.start & 1) == 0, error);
  }

  if (start != info.payloadSize)
    __builtin_trap();

  return 0;
}
