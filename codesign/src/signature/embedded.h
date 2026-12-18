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

#ifndef OSXCROSS_CODESIGN_SIGNATURE_EMBEDDED_H
#define OSXCROSS_CODESIGN_SIGNATURE_EMBEDDED_H

// The signature that LC_CODE_SIGNATURE or the trailer of a disk image
// points to: a SuperBlob with one or more CodeDirectories, the
// requirements, the entitlements and the CMS signature.

#include <cstdint>
#include <string>
#include <vector>

#include "common/util/bytes.h"
#include "dmg/dmg.h"
#include "common/formats/macho/image.h"
#include "signature/blob.h"
#include "signature/code-directory.h"

namespace signature {

struct EmbeddedSignature {
  EmbeddedSignature() : superBlobSize(0) {}

  std::vector<BlobEntry> blobs; // in the order of the SuperBlob
  // The CodeDirectory in slot 0 first, then the alternate ones in the order
  // of their slots; directoryBlobs has their bytes.
  std::vector<CodeDirectory> directories;
  std::vector<util::Bytes> directoryBlobs;
  uint32_t superBlobSize;

  const CodeDirectory &getPrimary() const { return directories.front(); }

  // The CodeDirectory that Apple's codesign shows and whose CDHash it
  // uses: the first of SHA-384, SHA-256, truncated SHA-256 and SHA-1.
  // 'blob' receives its bytes.
  const CodeDirectory &getBestDirectory(util::Bytes *blob = nullptr) const;

  // The indexes of the CodeDirectories in the order of their hash types,
  // in which Apple's codesign lists them.
  std::vector<size_t> getDirectoriesByHashType() const;

  // The blob of a slot; nullptr if there is none.
  const BlobEntry *findBlob(uint32_t slot) const;

  // Written by a linker: the flag linker-signed is set.
  bool isLinkerSigned() const;

  // The content of the CMS blob (slot 0x10000) without its header; empty
  // for an ad-hoc signature.
  util::Bytes getCMS() const;
};

// Reads a SuperBlob of an embedded signature. 'size' may be larger than
// the SuperBlob.
bool parseEmbeddedSignature(const uint8_t *data, size_t size,
                            EmbeddedSignature &signature, std::string &error);

// Reads the signature of a thin Mach-O file with LC_CODE_SIGNATURE.
bool readEmbeddedSignature(const util::Bytes &slice, const macho::Image &image,
                           EmbeddedSignature &signature, std::string &error);

// Reads the signature of a signed disk image.
bool readDiskImageSignature(const util::Bytes &data, const dmg::Image &image,
                            EmbeddedSignature &signature, std::string &error);

} // namespace signature

#endif // OSXCROSS_CODESIGN_SIGNATURE_EMBEDDED_H
