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

#include "signature/detached.h"

#include <set>
#include <utility>

namespace signature {

namespace {

// Info.plist and the disk image trailer must come from the input.
// A copy in the detached signature cannot stand in for either one.
bool validSlots(const EmbeddedSignature &signature) {
  std::set<uint32_t> seen;

  for (const BlobEntry &entry : signature.blobs) {
    if (entry.slot == SlotInfo || entry.slot == SlotRepSpecific ||
        !seen.insert(entry.slot).second)
      return false;
  }

  return true;
}

bool extractResources(std::vector<BlobEntry> &blobs, util::Bytes &resources) {
  for (auto it = blobs.begin(); it != blobs.end(); ++it) {
    if (it->slot != SlotResources)
      continue;

    if (getBlobMagic(it->blob) != MagicBlobWrapper)
      return false;

    resources.assign(it->blob.begin() + 8, it->blob.end());
    blobs.erase(it);
    return !findBlob(blobs, SlotResources);
  }

  return true;
}

} // unnamed namespace

bool DetachedSignature::read(uint32_t cpuType, EmbeddedSignature &out,
                             std::string &error) const {
  const auto it = signatures.find(cpuType);

  if (it == signatures.end()) {
    error = "no detached signature for this architecture";
    return false;
  }

  out = it->second;
  return true;
}

bool parseDetachedSignature(const util::Bytes &data, DetachedSignature &out,
                            std::string &error) {
  DetachedSignature result;
  std::string detail;
  error = "invalid or unsupported format for signature";

  if (data.size() < 12 || util::readBE32(data.data() + 4) != data.size())
    return false;

  if (getBlobMagic(data) == MagicEmbeddedSignature) {
    EmbeddedSignature &single = result.signatures[0];

    if (!parseEmbeddedSignature(data.data(), data.size(), single, detail) ||
        !validSlots(single) ||
        !extractResources(single.blobs, result.resources))
      return false;
  } else {
    std::vector<BlobEntry> entries;

    if (!parseSuperBlob(data.data(), data.size(), MagicDetachedSignature,
                        entries, detail))
      return false;

    bool shared = false;

    for (const BlobEntry &entry : entries) {
      const util::Bytes &blob = entry.blob;

      if (!entry.slot) {
        std::vector<BlobEntry> common;

        if (shared || !parseSuperBlob(blob.data(), blob.size(),
                                      MagicEmbeddedSignature, common,
                                      detail) ||
            !extractResources(common, result.resources) || !common.empty())
          return false;

        shared = true;
      } else {
        if (result.signatures.count(entry.slot))
          return false;

        EmbeddedSignature &arch = result.signatures[entry.slot];

        if (!parseEmbeddedSignature(blob.data(), blob.size(), arch, detail) ||
            !validSlots(arch) || arch.findBlob(SlotResources))
          return false;
      }
    }

    if (!shared || result.signatures.empty())
      return false;
  }

  out = std::move(result);
  error.clear();
  return true;
}

} // namespace signature
