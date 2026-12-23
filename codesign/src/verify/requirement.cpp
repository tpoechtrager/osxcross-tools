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
#include "sign/identifier.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/slots.h"
#include "common/codesign/signature/code-directory.h"
#include "common/codesign/signature/entitlements.h"

namespace verify {

bool getDesignatedRequirement(const signature::EmbeddedSignature &embedded,
                              util::Bytes &requirement, bool &isExplicit,
                              std::string &error) {
  const blob::Entry *set =
      blob::find(embedded.blobs, signature::SlotRequirements);
  std::vector<blob::Entry> entries;

  if (set && !requirements::parseSet(set->payload, entries, error))
    return false;

  for (const auto &entry : entries) {
    if (entry.type == requirements::TypeDesignated) {
      requirement = entry.payload;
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

requirements::Context makeContext(const VerifiedCode &code,
                                  plist::Value &infoPlistStorage,
                                  plist::Value &entitlementsStorage) {
  const signature::EmbeddedSignature &embedded = code.getSignature();
  requirements::Context context;
  util::Bytes blob;
  const signature::CodeDirectory &best =
      policy::getBestDirectory(embedded, &blob);
  context.identifier = embedded.getPrimary().identifier;
  context.cdHash = signature::getCDHash(blob, best.hashType);
  context.cdHash.resize(20);
  context.platform = code.getPlatform();
  context.certificates = code.getCertificates();

  if (sign::parseInfoPlistSection(code.getInfoPlist(), infoPlistStorage))
    context.infoPlist = &infoPlistStorage;

  std::string error;
  const blob::Entry *der =
      blob::find(embedded.blobs, signature::SlotDEREntitlements);
  const blob::Entry *xml =
      blob::find(embedded.blobs, signature::SlotEntitlements);

  if ((der && signature::decodeEntitlements(
                  util::Bytes(der->payload.begin() + 8, der->payload.end()),
                  entitlementsStorage, error)) ||
      (xml && plist::parse(std::string(xml->payload.begin() + 8,
                                       xml->payload.end()),
                           entitlementsStorage)))
    context.entitlements = &entitlementsStorage;

  return context;
}

bool checkRequirement(const std::vector<VerifiedCode> &verified,
                      const util::Bytes &requirement, bool &satisfied,
                      std::string &error) {
  satisfied = false;

  if (verified.empty()) {
    error = "no signature was checked";
    return false;
  }

  for (const VerifiedCode &code : verified) {
    plist::Value infoPlist, entitlements;

    if (!requirements::evaluate(requirement,
                                makeContext(code, infoPlist, entitlements),
                                satisfied, error)) {
      satisfied = false;
      return false;
    }

    if (!satisfied)
      return true;
  }

  return true;
}

} // namespace verify
