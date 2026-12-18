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

#include "verify/requirement.h"

#include "policy/directory.h"
#include "signature/blob.h"
#include "signature/code-directory.h"
#include "signature/entitlements.h"

namespace verify {

bool getDesignatedRequirement(const signature::EmbeddedSignature &embedded,
                              util::Bytes &requirement, bool &isExplicit,
                              std::string &error) {
  const signature::BlobEntry *set =
      embedded.findBlob(signature::SlotRequirements);
  std::vector<std::pair<uint32_t, util::Bytes>> entries;

  if (set && !requirements::parseSet(set->blob, entries, error))
    return false;

  for (const auto &entry : entries) {
    if (entry.first == requirements::TypeDesignated) {
      requirement = entry.second;
      isExplicit = true;
      return true;
    }
  }

  isExplicit = false;
  return requirements::compileExpression(getImplicitRequirement(embedded),
                                         requirement, error);
}

std::string getImplicitRequirement(
    const signature::EmbeddedSignature &embedded) {
  std::string text;

  for (size_t i : policy::getDirectoriesByHashType(embedded)) {
    const util::Bytes cdHash = signature::getCDHash(
        embedded.directoryBlobs[i], embedded.directories[i].hashType);
    text += (text.empty() ? "" : " or ") + std::string("cdhash H\"") +
            util::toHex(cdHash.data(), 20) + "\"";
  }

  return text;
}

requirements::Context makeContext(
    const signature::EmbeddedSignature &embedded, const macho::Image &image,
    const plist::Value *infoPlist, plist::Value &entitlementsStorage) {
  requirements::Context context;
  util::Bytes blob;
  const signature::CodeDirectory &best =
      policy::getBestDirectory(embedded, &blob);
  context.identifier = embedded.getPrimary().identifier;
  context.cdHash = signature::getCDHash(blob, best.hashType);
  context.cdHash.resize(20);
  context.platform = image.getPlatform();
  context.infoPlist = infoPlist;

  std::string error;
  const signature::BlobEntry *der =
      embedded.findBlob(signature::SlotDEREntitlements);
  const signature::BlobEntry *xml =
      embedded.findBlob(signature::SlotEntitlements);

  if ((der && signature::decodeEntitlements(
                  util::Bytes(der->blob.begin() + 8, der->blob.end()),
                  entitlementsStorage, error)) ||
      (xml && plist::parse(std::string(xml->blob.begin() + 8,
                                       xml->blob.end()),
                           entitlementsStorage)))
    context.entitlements = &entitlementsStorage;

  return context;
}

} // namespace verify
