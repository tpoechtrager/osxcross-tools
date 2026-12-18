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

#include "common/codesign/signature/detached.h"

#include <set>
#include <utility>

#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/slots.h"

namespace signature {

namespace {

// Info.plist and the disk image trailer must come from the input.
// A copy in the detached signature cannot stand in for either one.
bool validSlots(const EmbeddedSignature &signature) {
  std::set<uint32_t> seen;

  for (const blob::Entry &entry : signature.blobs) {
    if (entry.type == SlotInfo || entry.type == SlotRepSpecific ||
        !seen.insert(entry.type).second)
      return false;
  }

  return true;
}

bool extractResources(std::vector<blob::Entry> &blobs, util::Bytes &resources) {
  for (auto it = blobs.begin(); it != blobs.end(); ++it) {
    if (it->type != SlotResources)
      continue;

    if (blob::getMagic(it->payload) != blob::MagicBlobWrapper)
      return false;

    resources.assign(it->payload.begin() + 8, it->payload.end());
    blobs.erase(it);
    return !blob::find(blobs, SlotResources);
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

  if (blob::getMagic(data) == blob::MagicEmbeddedSignature) {
    EmbeddedSignature &single = result.signatures[0];

    if (!parseEmbeddedSignature(data.data(), data.size(), single, detail) ||
        !validSlots(single) ||
        !extractResources(single.blobs, result.resources))
      return false;
  } else {
    std::vector<blob::Entry> entries;

    if (!blob::parseSuperBlob(data.data(), data.size(),
                              blob::MagicDetachedSignature,
                              blob::SuperBlobProfile, entries, detail))
      return false;

    bool shared = false;

    for (const blob::Entry &entry : entries) {
      const util::Bytes &payload = entry.payload;

      if (!entry.type) {
        std::vector<blob::Entry> common;

        if (shared || !blob::parseSuperBlob(payload.data(), payload.size(),
                                            blob::MagicEmbeddedSignature,
                                            blob::SuperBlobProfile, common,
                                            detail) ||
            !extractResources(common, result.resources) || !common.empty())
          return false;

        shared = true;
      } else {
        if (result.signatures.count(entry.type))
          return false;

        EmbeddedSignature &arch = result.signatures[entry.type];

        if (!parseEmbeddedSignature(payload.data(), payload.size(), arch,
                                  detail) ||
            !validSlots(arch) || blob::find(arch.blobs, SlotResources))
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
