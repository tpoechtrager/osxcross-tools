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

// The test of the system libdeflate (see ../system-probe.sh). It links with
// common/formats/compress/gzip.cpp and zlib.cpp, so that it tests the calls
// that the tools make.
//
// It decodes a zlib stream that Python wrote and a zlib stream that it
// builds from its own output, and checks that a wrong Adler-32 is found. It
// encodes a fixed buffer at each level of the tool. The SHA-256 of each
// member must be the one that libdeflate 1.27 (the pinned version)
// gives, so that the tarballs do not depend on the version of the library on
// the machine. libdeflate has no function that reports its version, so the
// header and the library cannot be compared; the digests find a library of
// another version.
//
// "probe" prints the version of the header and exits with 0 if everything is
// right. Otherwise it prints the reason and exits with 1.
// "probe --print" prints the table of the digests, for the update of this
// file when the pinned version changes.

#include "common/crypto/builtin/sha.h"
#include "common/formats/compress/gzip.h"
#include "common/formats/compress/zlib.h"
#include "common/formats/third_party/probe-data.h"

#include <libdeflate.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

// 'plain' of probe::knownText(), compressed by Python's zlib module at
// level 6.
const uint8_t KnownZlib[] = {
    0x78, 0x9c, 0xab, 0x48, 0xd6, 0x2d, 0x4e, 0xc9, 0xd6, 0x4d, 0x4f, 0xcd,
    0x53, 0x28, 0x28, 0xca, 0x4f, 0x4a, 0x55, 0x30, 0x30, 0x34, 0x32, 0x36,
    0x31, 0x35, 0x33, 0xb7, 0xb0, 0xe4, 0xaa, 0x18, 0x95, 0x1b, 0x95, 0x1b,
    0x95, 0x1b, 0x95, 0xa3, 0x40, 0x0e, 0x00, 0x73, 0x56, 0x45, 0x10
};

// The SHA-256 of the gzip member of encodeGzipBlock() for levels 1 to 12.
const char *const MemberDigests[] = {
    "04e0c073d04b75076ecde79331e8eecd73b29156635df8f84d6b0523ed975172",
    "4425b90e185830829efdd8e84e05b1ba506aa6f70f280a3f946bd45c3453726b",
    "76e501b218f11c6bd797a6c1b88b024c982ae8bbb606dadc17699b9c1d21f84b",
    "c63e034420ea827ce37ab12943e1f46078715681406cb1a12542d669910fd69c",
    "b39090e331d5847f3b949c739fea9328784374c7d8c521f2d95482c3b12219eb",
    "e7ef18d962874ded8b0944bf41e94a927988c1a288c0192f4662e3ebd09db502",
    "83a017b4452ddb8a331cf084d7a0c350d9507201c9c6f7d63c6c8044f20fd1e1",
    "4531c9269f9eb41f1510caad265c0196c1260532d5ad5be8aa8701715d85bc8f",
    "2e3c9dfaac80f57cae3246c60e046efd8bba4e10dd4528f5e697fc8ccf83a9eb",
    "763ef1d071c8f7783353faee3b68dfbc14e1d288233e4926e353a0916e14ea43",
    "23f046df187c6a94a942a1b006b005263ef4f726e54103b67eb15f0e1f414049",
    "6bf24ebfaa5e649a8ad05b5c5c4fa6ab9a58600a7b50175f0c9fb013d1405f2d"
};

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
  const std::string text = probe::knownText();
  std::string error;
  std::vector<uint8_t> out(text.size());
  size_t outSize = 0;

  if (compress::decodeZlib(KnownZlib, sizeof(KnownZlib), out.data(),
                           out.size(), outSize, error) != compress::ZLIB_OK ||
      outSize != text.size() || memcmp(out.data(), text.data(), outSize) != 0)
    return fail("cannot decode the known zlib stream: " + error);

  std::vector<uint8_t> broken(KnownZlib, KnownZlib + sizeof(KnownZlib));
  broken.back() ^= 1;

  if (compress::decodeZlib(broken.data(), broken.size(), out.data(),
                           out.size(), outSize, error) == compress::ZLIB_OK)
    return fail("a wrong Adler-32 is not found");

  const std::vector<uint8_t> data = probe::testData();
  std::vector<uint8_t> six;

  for (int level = compress::GzipMinLevel; level <= compress::GzipMaxLevel;
       level++) {
    std::vector<uint8_t> member;

    if (!compress::encodeGzipBlock(level, data.data(), data.size(), member,
                                   error))
      return fail("cannot encode at level " + std::to_string(level) + ": " +
                  error);

    const std::string digest = sha256(member);

    if (print)
      printf("    \"%s\",\n", digest.c_str());
    else if (digest != MemberDigests[level - compress::GzipMinLevel])
      return fail("the members at level " + std::to_string(level) +
                  " differ from those of libdeflate 1.27");

    if (level == compress::GzipDefaultLevel)
      six = member;
  }

  if (print)
    return 0;

  // A zlib stream from the deflate data of the member (10 bytes of header and
  // 8 of trailer around it).
  std::vector<uint8_t> zlibStream = {0x78, 0x9c};
  zlibStream.insert(zlibStream.end(), six.begin() + 10, six.end() - 8);
  const uint32_t adler = libdeflate_adler32(1, data.data(), data.size());

  for (int shift = 24; shift >= 0; shift -= 8)
    zlibStream.push_back(static_cast<uint8_t>(adler >> shift));

  out.resize(data.size());

  if (compress::decodeZlib(zlibStream.data(), zlibStream.size(), out.data(),
                           out.size(), outSize, error) != compress::ZLIB_OK ||
      outSize != data.size() || out != data)
    return fail("cannot decode the stream that it encoded: " + error);

  printf("libdeflate %s\n", LIBDEFLATE_VERSION_STRING);
  return 0;
}
