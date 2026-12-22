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

#include "common/formats/archive/aea-signature.h"

#include <ctime>

#include "common/tests/harness/openssl.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

util::Bytes fixture(const std::string &name) {
  std::string data;
  REQUIRE(ut::readFile(ut::tmpDir() + "/" + name, data));
  return util::toBytes(data);
}

} // unnamed namespace

TEST("an AEA signature authenticates the tables and each segment read") {
  archive::AeaTrust trust;
  trust.intermediate = harness::runPython(
      "import runpy, sys\n"
      "sys.argv.pop(0)\n"
      "runpy.run_path(sys.argv[0])",
      {std::string(UT_COMMON_DIR) + "/tests/scripts/signed-aea.py",
       harness::requireOpenSSL()}).out;
  trust.root = fixture("anchor.der");
  trust.time = std::time(nullptr);

  archive::AeaInfo info;
  std::vector<archive::AeaSegment> segments;
  std::string error, message;
  auto list = [&](const util::Bytes &data) {
    archive::MemorySource source(data);
    return archive::listSignedAeaSegments(source, info, segments, error,
                                          message, trust);
  };

  util::Bytes data = fixture("valid.aea");
  REQUIRE(list(data));
  CHECK_CONTAINS(message, "Apple signature: ok (issuer, valid until ");
  REQUIRE(segments.size() == 3u);
  const size_t first = static_cast<size_t>(segments.front().offset);
  const size_t last = static_cast<size_t>(segments.back().offset);
  const size_t sig = 12 + util::readLE32(data.data() + 8);

  for (const archive::AeaSegment &segment : segments) {
    uint8_t *stored = data.data() + segment.offset;
    util::Bytes out(segment.size);
    REQUIRE(archive::decodeAeaSegment(segment, stored, out.data(),
                                      /*verify=*/true, error));
    stored[0] ^= 1;
    CHECK(!archive::decodeAeaSegment(segment, stored, out.data(),
                                     /*verify=*/false, error));
    CHECK_CONTAINS(error, "segment MAC");
    stored[0] ^= 1;
  }

  // Auth key, signature, padding, key, root, first and last cluster tables,
  // next MAC and the MAC of an unused slot.
  for (size_t pos : {size_t(16), sig + 5, sig + 127, sig + 128, sig + 224,
                     first - 176, last - 176, last - 96, last - 1}) {
    data[pos] ^= 1;
    CHECK(!list(data));
    CHECK(message.empty());
    data[pos] ^= 1;
  }

  data.push_back(1);
  CHECK(!list(data));
  data.pop_back();
  CHECK(!list(fixture("wrong-group.aea")));
  CHECK(!list(fixture("no-marker.aea")));
  CHECK(!list(fixture("bad-root.aea")));
  CHECK_CONTAINS(error, "root header MAC");

  archive::MemorySource source(data);
  CHECK(!archive::listAeaSegments(source, info, segments, error, &message));

  trust.time += 11 * 86400;
  REQUIRE(list(data));
  CHECK_CONTAINS(message, "the certificate has expired");
  trust.time += 300 * 86400;
  CHECK(!list(data));
  trust.time = std::time(nullptr);
  trust.intermediate.clear();
  CHECK(!list(data));
}
