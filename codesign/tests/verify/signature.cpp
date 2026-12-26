/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

// Signatures with blobs that codesign does not write.

#include "common/codesign/verify/signature.h"

#include <algorithm>

#include "common/base/macho/image.h"
#include "common/codesign/signature/slots.h"
#include "harness/bundles.h"
#include "harness/program.h"
#include "harness/signatures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"
#include "common/codesign/verify/macho.h"

namespace {

// The blobs of a program that is signed ad hoc with --digest-algorithm=
// 'types'.
class Program {
public:
  explicit Program(const std::string &types = "sha256")
      : path(harness::copyMachO("arm64-exe", "tool")) {
    REQUIRE(harness::runCodesign({"-f", "-s", "-", "--digest-algorithm=" +
                                  types, path})
                .exitCode == 0);
    blobs = harness::readBlobs(path);
  }

  // Adds a blob whose hash is in the special slot 'slot' of the CodeDirectory
  // if 'covered' is set.
  void addBlob(uint32_t slot, bool covered) {
    util::Bytes payload;
    util::appendBE32(payload, blob::MagicBlobWrapper);
    util::appendBE32(payload, 12);
    util::appendBE32(payload, 0x61626364);
    harness::setBlob(blobs, slot, payload);

    if (!covered)
      return;

    harness::editDirectory(blobs, [&](signature::CodeDirectory &directory) {
      if (directory.specialSlots.size() < slot)
        directory.specialSlots.resize(
            slot, util::Bytes(directory.getHashSize(), 0));

      directory.specialSlots[slot - 1] = signature::hashData(
          directory.hashType, payload.data(), payload.size());
    });
  }

  verify::Result check(bool quick = false) const {
    std::string data, error;
    REQUIRE(ut::readFile(path, data));
    macho::Image image;
    const util::Bytes code = util::toBytes(data);
    REQUIRE(macho::parseImage(code, image, error));
    const util::Bytes superBlob =
        blob::makeSuperBlob(blob::MagicEmbeddedSignature, blobs);
    signature::EmbeddedSignature embedded;
    REQUIRE(signature::parseEmbeddedSignature(
        superBlob.data(), superBlob.size(), embedded, error));
    verify::Options options;
    options.quick = quick;
    verify::Result result;
    const bool valid =
        verify::checkSignature(code.data(), image.signatureOffset, embedded,
                               verify::Components(), options, result);
    CHECK_EQ(valid, result.status == verify::VALID);
    CHECK_EQ(valid, !result.verified.empty());
    return result;
  }

  std::string path;
  std::vector<blob::Entry> blobs;
};

} // unnamed namespace

TEST("a signature in front of the code") {
  // The CodeDirectory covers only the load commands. Apple's codesign accepts
  // this file.
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(harness::runCodesign({"-f", "-s", "-", path}).exitCode == 0);
  std::vector<blob::Entry> blobs = harness::readBlobs(path);
  std::string text, error;
  REQUIRE(ut::readFile(path, text));
  util::Bytes data = util::toBytes(text);
  macho::Image image;
  REQUIRE(macho::parseImage(data, image, error));
  REQUIRE(verify::verifyMachO(data, verify::Options()).status ==
          verify::VALID);

  const uint32_t offset =
      static_cast<uint32_t>(image.headerSize) + image.commandsSize;
  util::writeLE32(data.data() + image.signatureCommandOffset + 8, offset);
  util::writeLE32(data.data() + image.signatureCommandOffset + 12,
                  static_cast<uint32_t>(data.size()) - offset);
  harness::editDirectory(blobs, [&](signature::CodeDirectory &directory) {
    directory.codeLimit = offset;
    directory.codeSlots = signature::hashPages(
        data.data(), offset, directory.getPageSize(), directory.hashType);
  });
  const util::Bytes superBlob =
      blob::makeSuperBlob(blob::MagicEmbeddedSignature, blobs);
  std::copy(superBlob.begin(), superBlob.end(),
            data.begin() + static_cast<ptrdiff_t>(offset));
  const verify::Result result = verify::verifyMachO(data, verify::Options());
  CHECK_EQ(result.status, verify::INVALID);
  CHECK_EQ(result.detail, "the signature does not cover the code");
}

TEST("blobs that stand for a file") {
  const Program program;
  CHECK_EQ(program.check().status, verify::VALID);

  // Apple's codesign on macOS 26 has the same results.
  const struct {
    uint32_t slot;
    verify::Status status;
  } cases[] = {
      {signature::SlotInfo, verify::INVALID_INFO_PLIST},
      {signature::SlotResources, verify::INVALID_RESOURCE_DIRECTORY},
      {signature::SlotApplication, verify::INVALID},
      {signature::SlotRepSpecific, verify::INVALID},
      {12, verify::VALID},
  };

  for (const auto &item : cases) {
    ut::Context context(std::to_string(item.slot));
    Program changed = program;
    changed.addBlob(item.slot, /*covered=*/true);
    CHECK_EQ(changed.check().status, item.status);
    CHECK_EQ(changed.check(/*quick=*/true).status, item.status);
  }
}

TEST("a blob that no CodeDirectory covers") {
  // Apple's codesign accepts it.
  Program program;
  program.addBlob(signature::SlotDEREntitlements, /*covered=*/false);

  for (bool quick : {false, true}) {
    const verify::Result result = program.check(quick);
    CHECK_EQ(result.status, verify::INVALID);
    CHECK_EQ(result.detail, "the blob of special slot 7 is not covered");
  }
}

TEST("two CodeDirectories with the same hash type") {
  Program program("sha1,sha256");
  CHECK_EQ(program.check().status, verify::VALID);
  const blob::Entry *primary =
      blob::find(program.blobs, signature::SlotCodeDirectory);
  REQUIRE(primary);
  harness::setBlob(program.blobs, signature::SlotAlternateCodeDirectories,
                   util::Bytes(primary->payload));
  CHECK_EQ(program.check().status, verify::UNSUPPORTED_SIGNATURE);
}
