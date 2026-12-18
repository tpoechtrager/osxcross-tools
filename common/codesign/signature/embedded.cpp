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

#include "common/codesign/signature/embedded.h"

#include "common/codesign/signature/slots.h"

namespace signature {

const blob::Entry *EmbeddedSignature::findBlob(uint32_t slot) const {
  return blob::find(blobs, slot);
}

bool EmbeddedSignature::isLinkerSigned() const {
  return !directories.empty() && (getPrimary().flags & FlagLinkerSigned);
}

util::Bytes EmbeddedSignature::getCMS() const {
  const blob::Entry *entry = findBlob(SlotSignature);

  if (!entry || entry->payload.size() <= 8)
    return util::Bytes();

  return util::Bytes(entry->payload.begin() + 8, entry->payload.end());
}

bool parseEmbeddedSignature(const uint8_t *data, size_t size,
                            EmbeddedSignature &signature, std::string &error) {
  EmbeddedSignature result;

  if (!blob::parseSuperBlob(data, size, blob::MagicEmbeddedSignature,
                            blob::SuperBlobProfile, result.blobs, error))
    return false;

  result.superBlobSize = util::readBE32(data + 4);

  for (uint32_t slot = SlotCodeDirectory;
       slot < SlotAlternateCodeDirectories + AlternateCodeDirectoryLimit;
       slot = slot == SlotCodeDirectory ? SlotAlternateCodeDirectories
                                        : slot + 1) {
    const blob::Entry *entry = result.findBlob(slot);

    if (!entry)
      continue;

    CodeDirectory directory;

    if (!parseCodeDirectory(entry->payload, directory, error))
      return false;

    result.directories.push_back(directory);
    result.directoryBlobs.push_back(entry->payload);
  }

  if (!result.findBlob(SlotCodeDirectory)) {
    error = "the code signature has no CodeDirectory";
    return false;
  }

  signature = result;
  return true;
}

bool readEmbeddedSignature(const util::Bytes &slice, const macho::Image &image,
                           EmbeddedSignature &signature, std::string &error) {
  if (!image.hasSignature) {
    error = "code object is not signed at all";
    return false;
  }

  return parseEmbeddedSignature(slice.data() + image.signatureOffset,
                                image.signatureSize, signature, error);
}

} // namespace signature
