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

#include "signature/embedded.h"

namespace signature {

const BlobEntry *EmbeddedSignature::findBlob(uint32_t slot) const {
  return signature::findBlob(blobs, slot);
}

bool EmbeddedSignature::isLinkerSigned() const {
  return !directories.empty() && (getPrimary().flags & FlagLinkerSigned);
}

util::Bytes EmbeddedSignature::getCMS() const {
  const BlobEntry *entry = findBlob(SlotSignature);

  if (!entry || entry->blob.size() <= 8)
    return util::Bytes();

  return util::Bytes(entry->blob.begin() + 8, entry->blob.end());
}

bool parseEmbeddedSignature(const uint8_t *data, size_t size,
                            EmbeddedSignature &signature, std::string &error) {
  EmbeddedSignature result;

  if (!parseSuperBlob(data, size, MagicEmbeddedSignature, result.blobs,
                      error))
    return false;

  result.superBlobSize = util::readBE32(data + 4);

  for (uint32_t slot = SlotCodeDirectory;
       slot < SlotAlternateCodeDirectories + AlternateCodeDirectoryLimit;
       slot = slot == SlotCodeDirectory ? SlotAlternateCodeDirectories
                                        : slot + 1) {
    const BlobEntry *entry = result.findBlob(slot);

    if (!entry)
      continue;

    CodeDirectory directory;

    if (!parseCodeDirectory(entry->blob, directory, error))
      return false;

    result.directories.push_back(directory);
    result.directoryBlobs.push_back(entry->blob);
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
