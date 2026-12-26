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

#include "bundle/detached.h"
#include "common/codesign/bundle/detached.h"

#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/slots.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

bundle::Bundle makeBundle() {
  bundle::Bundle bundle;
  bundle.root = ut::tmpDir() + "/Res.bundle";
  bundle.contentDir = bundle.root + "/Contents";
  REQUIRE(ut::writeFile(bundle.contentDir + "/_CodeSignature/CodeResources",
                        "resources"));
  return bundle;
}

// A CodeDirectory blob with the fewest fields that parseCodeDirectory()
// takes: version 0x20001, no slots, identifier "x".
util::Bytes makeDirectory(uint8_t hashType) {
  util::Bytes blob(44 + 2, 0);
  util::writeBE32(blob.data(), blob::MagicCodeDirectory);
  util::writeBE32(blob.data() + 4, static_cast<uint32_t>(blob.size()));
  util::writeBE32(blob.data() + 8, 0x20001);
  util::writeBE32(blob.data() + 16, 46); // hash offset
  util::writeBE32(blob.data() + 20, 44); // identifier offset
  blob[36] = hashType == 1 ? 20 : 32;
  blob[37] = hashType;
  blob[44] = 'x';
  return blob;
}

std::string readSlot(const bundle::Bundle &bundle, const std::string &name) {
  std::string content;

  if (!ut::readFile(bundle.contentDir + "/_CodeSignature/" + name, content))
    return "missing";

  return content;
}

} // unnamed namespace

TEST("the files of a detached signature") {
  const bundle::Bundle bundle = makeBundle();
  const util::Bytes requirements =
      blob::make(blob::MagicRequirements, util::Bytes(4, 0));
  const util::Bytes cms(10, 0x30);
  const util::Bytes superBlob = blob::makeSuperBlob(
      blob::MagicEmbeddedSignature,
      {{signature::SlotCodeDirectory, makeDirectory(1)},
       {signature::SlotRequirements, requirements},
       {signature::SlotAlternateCodeDirectories, makeDirectory(2)},
       {signature::SlotSignature,
        blob::make(blob::MagicBlobWrapper, cms)}});
  std::string error;
  CHECK(!bundle::hasDetachedSignature(bundle));
  REQUIRE(bundle::writeDetachedSignature(bundle, superBlob, error));
  CHECK(bundle::hasDetachedSignature(bundle));

  // The names of Apple's codesign, and the CMS signature without a blob
  // header.
  CHECK(readSlot(bundle, "CodeDirectory") ==
        util::toString(makeDirectory(1)));
  CHECK(readSlot(bundle, "CodeRequirements-1") ==
        util::toString(makeDirectory(2)));
  CHECK(readSlot(bundle, "CodeRequirements") == util::toString(requirements));
  CHECK(readSlot(bundle, "CodeSignature") == util::toString(cms));

  signature::EmbeddedSignature embedded;
  REQUIRE(bundle::readDetachedSignature(bundle, embedded, error));
  CHECK_EQ(embedded.directories.size(), 2u);
  CHECK(embedded.getCMS() == cms);
  CHECK(blob::find(embedded.blobs, signature::SlotRequirements)->payload ==
        requirements);

  // A new signature replaces all files of the old one.
  REQUIRE(bundle::writeDetachedSignature(
      bundle,
      blob::makeSuperBlob(
          blob::MagicEmbeddedSignature,
          {{signature::SlotCodeDirectory, makeDirectory(2)},
           {signature::SlotSignature,
            blob::make(blob::MagicBlobWrapper,
                       util::Bytes())}}),
      error));
  CHECK_EQ(readSlot(bundle, "CodeRequirements-1"), "missing");
  CHECK_EQ(readSlot(bundle, "CodeRequirements"), "missing");
  CHECK_EQ(readSlot(bundle, "CodeSignature"), "");

  REQUIRE(bundle::removeDetachedSignature(bundle, error));
  CHECK(!bundle::hasDetachedSignature(bundle));
  CHECK_EQ(readSlot(bundle, "CodeResources"), "missing");
  CHECK(!bundle::readDetachedSignature(bundle, embedded, error));
  CHECK_EQ(error, "code object is not signed at all");
}

TEST("a failed replacement restores old signature slots") {
  const bundle::Bundle bundle = makeBundle();
  const util::Bytes old = blob::makeSuperBlob(
      blob::MagicEmbeddedSignature,
      {{signature::SlotCodeDirectory, makeDirectory(1)},
       {signature::SlotAlternateCodeDirectories, makeDirectory(2)}});
  std::string error;
  REQUIRE(bundle::writeDetachedSignature(bundle, old, error));
  const std::string dir = bundle.contentDir + "/_CodeSignature/";
  REQUIRE(ut::makeDirs(dir + "CodeSignature"));
  const util::Bytes replacement = blob::makeSuperBlob(
      blob::MagicEmbeddedSignature,
      {{signature::SlotCodeDirectory, makeDirectory(2)},
       {signature::SlotSignature,
        blob::make(blob::MagicBlobWrapper, util::Bytes())}});
  CHECK(!bundle::writeDetachedSignature(bundle, replacement, error));
  CHECK_CONTAINS(error, "CodeSignature: not a regular file");
  CHECK(readSlot(bundle, "CodeDirectory") == util::toString(makeDirectory(1)));
  CHECK(readSlot(bundle, "CodeRequirements-1") ==
        util::toString(makeDirectory(2)));
}
