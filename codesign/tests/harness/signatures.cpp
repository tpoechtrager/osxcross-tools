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

#include "harness/signatures.h"

#include <algorithm>

#include "common/base/macho/image.h"
#include "common/base/macho/macho.h"
#include "common/codesign/signature/embedded.h"
#include "common/codesign/signature/slots.h"
#include "common/crypto/cms/cms.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

namespace {

util::Bytes readImage(const std::string &path, macho::Image &image) {
  std::string data, error;
  REQUIRE(ut::readFile(path, data));
  const util::Bytes bytes = util::toBytes(data);

  if (!macho::parseImage(bytes, image, error))
    FAIL(path + ": " + error);

  REQUIRE(image.hasSignature);
  return bytes;
}

} // unnamed namespace

std::vector<blob::Entry> readBlobs(const std::string &path) {
  macho::Image image;
  const util::Bytes data = readImage(path, image);
  signature::EmbeddedSignature embedded;
  std::string error;

  if (!signature::readEmbeddedSignature(data, image, embedded, error))
    FAIL(path + ": " + error);

  return embedded.blobs;
}

void writeBlobs(const std::string &path,
                const std::vector<blob::Entry> &blobs) {
  macho::Image image;
  util::Bytes data = readImage(path, image);
  util::Bytes signature =
      blob::makeSuperBlob(blob::MagicEmbeddedSignature, blobs);
  REQUIRE(signature.size() <= image.signatureSize);
  signature.resize(image.signatureSize);
  std::copy(signature.begin(), signature.end(),
            data.begin() + static_cast<ptrdiff_t>(image.signatureOffset));
  REQUIRE(ut::writeFile(path, util::toString(data), 0755));
}

void setBlob(std::vector<blob::Entry> &blobs, uint32_t slot,
             const util::Bytes &payload) {
  auto position = blobs.begin();

  while (position != blobs.end() && position->type < slot)
    ++position;

  if (position != blobs.end() && position->type == slot)
    position->payload = payload;
  else
    blobs.insert(position, blob::Entry{slot, payload});
}

void editDirectory(
    std::vector<blob::Entry> &blobs,
    const std::function<void(signature::CodeDirectory &)> &edit,
    uint32_t slot) {
  const blob::Entry *entry = blob::find(blobs, slot);
  REQUIRE(entry);
  signature::CodeDirectory directory;
  std::string error;
  REQUIRE(signature::parseCodeDirectory(entry->payload, directory, error));
  edit(directory);
  setBlob(blobs, slot, directory.encode());
}

void signBlobs(
    std::vector<blob::Entry> &blobs, const x509::Identity &identity,
    const std::function<void(std::vector<cms::CodeDirectoryHash> &)> &edit,
    const cms::Timestamper &timestamper) {
  std::vector<cms::CodeDirectoryHash> hashes;
  std::string error;

  for (const blob::Entry &entry : blobs) {
    if (blob::getMagic(entry.payload) != blob::MagicCodeDirectory)
      continue;

    signature::CodeDirectory directory;
    REQUIRE(signature::parseCodeDirectory(entry.payload, directory, error));
    hashes.push_back(cms::CodeDirectoryHash{
        directory.hashType,
        crypto::hash(signature::getHashAlgorithm(directory.hashType),
                     entry.payload)});
  }

  if (edit)
    edit(hashes);

  util::Bytes der;

  if (!cms::sign(identity, blobs.front().payload, hashes, 1700000000, der,
                 error, timestamper))
    FAIL(error);

  setBlob(blobs, signature::SlotSignature,
          blob::make(blob::MagicBlobWrapper, der));
}

void sealResources(const std::string &executable,
                   const std::string &codeResources, const std::string &data) {
  REQUIRE(ut::writeFile(codeResources, data));
  std::vector<blob::Entry> blobs = readBlobs(executable);

  for (const blob::Entry &entry : readBlobs(executable)) {
    if (blob::getMagic(entry.payload) != blob::MagicCodeDirectory)
      continue;

    editDirectory(blobs, [&](signature::CodeDirectory &directory) {
      REQUIRE(directory.specialSlots.size() >= signature::SlotResources);
      directory.specialSlots[signature::SlotResources - 1] = crypto::hash(
          signature::getHashAlgorithm(directory.hashType),
          util::toBytes(data));
    }, entry.type);
  }

  writeBlobs(executable, blobs);
}

void writeUniversal(const std::string &path,
                    const std::vector<std::string> &slices) {
  const uint32_t alignment = 14;
  util::Bytes file;
  util::appendBE32(file, macho::MagicFat);
  util::appendBE32(file, static_cast<uint32_t>(slices.size()));
  file.resize(8 + 20 * slices.size());

  for (size_t i = 0; i < slices.size(); ++i) {
    std::string data;
    REQUIRE(ut::readFile(slices[i], data));
    const util::Bytes slice = util::toBytes(data);
    file.resize(util::alignUp(file.size(), uint64_t(1) << alignment));
    uint8_t *entry = file.data() + 8 + 20 * i;
    // The CPU type and subtype from the little-endian Mach-O header.
    std::reverse_copy(slice.begin() + 4, slice.begin() + 8, entry);
    std::reverse_copy(slice.begin() + 8, slice.begin() + 12, entry + 4);
    util::writeBE32(entry + 8, static_cast<uint32_t>(file.size()));
    util::writeBE32(entry + 12, static_cast<uint32_t>(slice.size()));
    util::writeBE32(entry + 16, alignment);
    util::append(file, slice);
  }

  REQUIRE(ut::writeFile(path, util::toString(file), 0755));
}

x509::Identity readIdentity(const std::string &path) {
  std::string data, error;
  REQUIRE(ut::readFile(path, data));
  x509::KeyFile contents;
  REQUIRE(x509::readKeyFile(util::toBytes(data), "", contents, error) ==
          x509::PKCS12_OK);
  const std::vector<x509::Identity> identities =
      x509::buildIdentities(contents);
  REQUIRE(identities.size() == 1);
  return identities.front();
}

} // namespace harness
