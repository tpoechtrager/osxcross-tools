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

#include <algorithm>

namespace signature {

const BlobEntry *EmbeddedSignature::findBlob(uint32_t slot) const {
  return signature::findBlob(blobs, slot);
}

const CodeDirectory &EmbeddedSignature::getBestDirectory(
    util::Bytes *blob) const {
  static const uint8_t Priorities[] = {HashTypeSHA384, HashTypeSHA256,
                                       HashTypeSHA256Truncated, HashTypeSHA1};
  size_t best = 0;

  for (uint8_t type : Priorities) {
    const auto found =
        std::find_if(directories.begin(), directories.end(),
                     [type](const CodeDirectory &directory) {
                       return directory.hashType == type;
                     });

    if (found != directories.end()) {
      best = static_cast<size_t>(found - directories.begin());
      break;
    }
  }

  if (blob)
    *blob = directoryBlobs[best];

  return directories[best];
}

std::vector<size_t> EmbeddedSignature::getDirectoriesByHashType() const {
  std::vector<size_t> indexes;

  for (size_t i = 0; i < directories.size(); ++i)
    indexes.push_back(i);

  std::stable_sort(indexes.begin(), indexes.end(), [this](size_t a, size_t b) {
    return directories[a].hashType < directories[b].hashType;
  });
  return indexes;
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

namespace {

// 'size' may be larger than the SuperBlob.
bool parseSignature(const uint8_t *data, size_t size,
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

} // unnamed namespace

bool readEmbeddedSignature(const util::Bytes &slice, const macho::Image &image,
                           EmbeddedSignature &signature, std::string &error) {
  if (!image.hasSignature) {
    error = "code object is not signed at all";
    return false;
  }

  return parseSignature(slice.data() + image.signatureOffset,
                        image.signatureSize, signature, error);
}

bool readDiskImageSignature(const util::Bytes &data, const dmg::Image &image,
                            EmbeddedSignature &signature, std::string &error) {
  if (!image.signatureSize) {
    error = "code object is not signed at all";
    return false;
  }

  return parseSignature(data.data() + image.dataEnd, image.signatureSize,
                        signature, error);
}

} // namespace signature
