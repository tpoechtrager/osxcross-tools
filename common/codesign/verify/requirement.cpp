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

#include "common/codesign/verify/requirement.h"

#include "common/codesign/verify/directory.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/slots.h"
#include "common/codesign/signature/code-directory.h"
#include "common/codesign/signature/entitlements.h"
#include "common/codesign/signature/info-plist.h"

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

  for (size_t i : verify::getDirectoriesByHashType(embedded)) {
    const util::Bytes cdHash = signature::getCDHash(
        embedded.directoryBlobs[i], embedded.directories[i].hashType);
    text += (text.empty() ? "" : " or ") + std::string("cdhash H\"") +
            util::toHex(cdHash.data(), 20) + "\"";
  }

  return text;
}

bool makeContext(const VerifiedCode &code, plist::Value &infoPlistStorage,
                 plist::Value &entitlementsStorage,
                 requirements::Context &context) {
  const signature::EmbeddedSignature &embedded = code.getSignature();
  util::Bytes blob;
  const signature::CodeDirectory &best =
      verify::getBestDirectory(embedded, &blob);
  context = requirements::Context();
  context.identifier = embedded.getPrimary().identifier;
  context.cdHash = signature::getCDHash(blob, best.hashType);
  context.cdHash.resize(20);
  context.platform = best.platform;
  context.certificates = code.getCertificates();

  if (signature::parseInfoPlistSection(code.getInfoPlist(), infoPlistStorage))
    context.infoPlist = &infoPlistStorage;

  const blob::Entry *der =
      blob::find(embedded.blobs, signature::SlotDEREntitlements);
  const blob::Entry *xml =
      blob::find(embedded.blobs, signature::SlotEntitlements);

  if (!der && !xml)
    return true;

  // The XML is not looked at if there is DER, whatever that contains.
  const util::Bytes &payload = (der ? der : xml)->payload;

  if (blob::getMagic(payload) !=
      (der ? blob::MagicDEREntitlements : blob::MagicEntitlements))
    return true;

  const util::Bytes data(payload.begin() + 8, payload.end());
  std::string ignored;

  if (!(der ? signature::decodeEntitlements(data, entitlementsStorage, ignored)
            : plist::parse(util::toString(data), entitlementsStorage) &&
                  entitlementsStorage.type == plist::Value::DICT))
    return false;

  context.entitlements = &entitlementsStorage;
  return true;
}

bool evaluateRequirement(const VerifiedCode &code,
                         const util::Bytes &requirement, bool &satisfied,
                         std::string &error) {
  plist::Value infoPlist, entitlements;
  requirements::Context context;
  const bool complete = makeContext(code, infoPlist, entitlements, context);

  // Also without the entitlements, for the error of an invalid requirement.
  if (!requirements::evaluate(requirement, context, satisfied, error))
    return false;

  satisfied = satisfied && complete;
  return true;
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
    if (!evaluateRequirement(code, requirement, satisfied, error)) {
      satisfied = false;
      return false;
    }

    if (!satisfied)
      return true;
  }

  return true;
}

} // namespace verify
