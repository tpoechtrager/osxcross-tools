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

// The test of the system liblzma (see ../system-probe.sh). It links with
// common/formats/compress/xz.cpp, so that it tests the calls that the tools
// make.
//
// It checks that the header and the library have the same version, decodes
// an xz stream that Python wrote, and encodes a fixed buffer at each level
// of the tool. The SHA-256 of each result must be the one that liblzma
// 5.8.5 (the pinned version) gives, so that the tarballs do not depend on
// the version of the library on the machine.
//
// "probe" prints the version of the library and exits with 0 if everything
// is right. Otherwise it prints the reason and exits with 1.
// "probe --print" prints the table of the digests, for the update of this file
// when the pinned version changes.

#include "common/crypto/builtin/sha.h"
#include "common/formats/compress/xz.h"
#include "common/formats/third_party/probe-data.h"

#include <lzma.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

// 'plain' of probe::knownText(), compressed by Python's lzma module (CRC64,
// preset 6).
const uint8_t KnownXz[] = {
    0xfd, 0x37, 0x7a, 0x58, 0x5a, 0x00, 0x00, 0x04, 0xe6, 0xd6, 0xb4, 0x46,
    0x02, 0x00, 0x21, 0x01, 0x16, 0x00, 0x00, 0x00, 0x74, 0x2f, 0xe5, 0xa3,
    0xe0, 0x04, 0x5f, 0x00, 0x29, 0x5d, 0x00, 0x3c, 0x18, 0xc1, 0xa5, 0xc9,
    0x9d, 0x1f, 0xf7, 0x26, 0x3b, 0x1a, 0x78, 0x90, 0xb8, 0x76, 0x58, 0xd4,
    0x0d, 0xe8, 0x94, 0xa7, 0x60, 0x47, 0xae, 0xce, 0x39, 0xde, 0xce, 0x2c,
    0x49, 0x33, 0xff, 0x7c, 0xd6, 0xbd, 0x7a, 0x96, 0x04, 0x2f, 0x6f, 0x8d,
    0x00, 0x00, 0x00, 0x00, 0xe7, 0x36, 0x4a, 0xe6, 0xc7, 0x17, 0xf7, 0x88,
    0x00, 0x01, 0x45, 0xe0, 0x08, 0x00, 0x00, 0x00, 0x32, 0xa0, 0xa0, 0x71,
    0xb1, 0xc4, 0x67, 0xfb, 0x02, 0x00, 0x00, 0x00, 0x00, 0x04, 0x59, 0x5a
};

// The SHA-256 of the block of encodeXzBlock() for levels 0 to 9.
const char *const BlockDigests[] = {
    "f7a68d35e22e5c70b7635eaf6fcbe04224bb4209d16fb48beafcff8604a4ca49",
    "a0f3f34dafd6cc4cc54c920e4ad17b61e6aacb3452f9d152c864bae773fb11fd",
    "037932f8f47c2e4c2297e5a17589487fa8821d62fa157d9aa2d1a840cf8c2830",
    "67dbdc028f47f477dadc4aea35722511b65b3d3d06ad0b18bb4d14a3db52a41d",
    "8a6ee2d613e6c29c4e1cafe4935ec5da5ff3708b13bb377f9af7eab84301286c",
    "1bd220aa72b4503897f8ac7f67d5d8c1f48e9ea9675d298d217c04d563ebc712",
    "88c376a57de69ad319345453ff35410a6b623c74ebd3c2baa70aa6a7804b5602",
    "fe170015a535bc1f3afb63e0eae2c302574fa2719c28d42f29962e47ef9d009c",
    "1f1b82f0fd68453f6df21298c15c97777da3e1d6409e1be456fb8b65dfefdf6e",
    "9340dbcfe4f47400fbe4a2aa09eb699f57cd8ee79a7e8a3380b2b5263605c141"
};

const int Levels = 10;

std::string sha256(const std::vector<uint8_t> &bytes) {
  crypto::builtin::Sha256 sha;
  uint8_t digest[crypto::builtin::Sha256::DigestSize];
  std::string hex;

  sha.update(bytes.data(), bytes.size());
  sha.finish(digest);

  for (uint8_t byte : digest) {
    char text[3];
    snprintf(text, sizeof(text), "%02x", byte);
    hex += text;
  }

  return hex;
}

int fail(const std::string &reason) {
  printf("%s\n", reason.c_str());
  return 1;
}

} // namespace

int main(int argc, char **argv) {
  const bool print = argc > 1 && strcmp(argv[1], "--print") == 0;

  if (!print && LZMA_VERSION != lzma_version_number()) {
    return fail("the header is liblzma " + std::to_string(LZMA_VERSION) +
                " and the library is " +
                std::to_string(lzma_version_number()) + " (they differ)");
  }

  std::string error;
  std::vector<uint8_t> out;
  const std::string text = probe::knownText();

  if (!compress::decodeXz(KnownXz, sizeof(KnownXz), out, 1u << 20, error) ||
      std::string(out.begin(), out.end()) != text)
    return fail("cannot decode the known xz stream: " + error);

  const std::vector<uint8_t> data = probe::testData();
  compress::XzBlock six;

  for (int level = 0; level < Levels; level++) {
    compress::XzBlock block;
    compress::XzBlock pieces;
    std::atomic<uint64_t> consumed(0);

    if (!compress::encodeXzBlock(level, data.data(), data.size(), block, error))
      return fail("cannot encode at level " + std::to_string(level) + ": " +
                  error);

    if (!compress::encodeXzBlock(level, data.data(), data.size(), pieces,
                                 error, &consumed, 4096))
      return fail("cannot encode in pieces at level " +
                  std::to_string(level) + ": " + error);

    const std::string digest = sha256(block.data);

    if (print) {
      printf("    \"%s\",\n", digest.c_str());
    } else if (digest != BlockDigests[level]) {
      return fail("the blocks at level " + std::to_string(level) +
                  " differ from those of liblzma 5.8.5");
    } else if (sha256(pieces.data) != digest ||
               consumed.load() != data.size()) {
      return fail("the encoder gives other bytes in pieces at level " +
                  std::to_string(level));
    }

    if (level == 6)
      six = block;
  }

  if (print)
    return 0;

  compress::XzStream stream;
  std::vector<uint8_t> file;
  std::vector<uint8_t> trailer;

  stream.header(file);

  if (!stream.add(six, error) || !stream.trailer(trailer, error))
    return fail("cannot end the xz stream: " + error);

  file.insert(file.end(), six.data.begin(), six.data.end());
  file.insert(file.end(), trailer.begin(), trailer.end());

  if (!compress::decodeXz(file.data(), file.size(), out, 1u << 22, error) ||
      out != data)
    return fail("cannot decode the stream that it encoded: " + error);

  printf("liblzma %s\n", lzma_version_string());
  return 0;
}
