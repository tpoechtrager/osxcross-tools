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

#include "common/codesign/verify/signature.h"

#include <set>

#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/slots.h"
#include "common/codesign/signature/code-directory.h"
#include "common/codesign/verify/directory.h"

namespace verify {

namespace {

bool fail(Result &result, const std::string &detail) {
  result.status = INVALID;
  result.detail = detail;
  return false;
}

bool checkDirectory(const PageHashes &pageHashes, uint64_t codeLimit,
                    const signature::EmbeddedSignature &embedded,
                    const signature::CodeDirectory &directory,
                    const Components &components, const Options &options,
                    Result &result) {
  const uint8_t type = directory.hashType;
  const size_t hashSize = directory.getHashSize();

  if (signature::getHashAlgorithm(type) == crypto::UNKNOWN_HASH_ALGORITHM)
    return fail(result, "unsupported hash type");

  // Apple's codesign checks the special slots before the code, which
  // decides the message when Info.plist is also the code of a bundle
  // without a main executable.
  const util::Bytes zero(hashSize, 0);

  for (uint32_t slot = 1; slot <= directory.specialSlots.size(); ++slot) {
    const util::Bytes &stored = directory.specialSlots[slot - 1];
    const blob::Entry *blob = blob::find(embedded.blobs, slot);
    util::Bytes actual;

    if (blob) {
      actual = signature::hashData(type, blob->payload.data(),
                                   blob->payload.size());
    } else if (slot == signature::SlotInfo) {
      if (stored == zero)
        continue;

      // errSecCSInfoPlistFailed, as for a changed Info.plist
      // (errorForSlot() in SecStaticCode).
      if (!components.hasInfoPlist) {
        fail(result, "Info.plist is bound but missing");
        result.status = INVALID_INFO_PLIST;
        return false;
      }

      actual = signature::hashData(type, components.infoPlist.data(),
                                   components.infoPlist.size());
    } else if (slot == signature::SlotResources) {
      if (stored == zero || options.quick || options.ignoreResources)
        continue;

      if (!components.hasResources ||
          signature::hashData(type, components.resources.data(),
                              components.resources.size()) != stored) {
        fail(result, "CodeResources is missing or has been modified");
        result.status = INVALID_RESOURCE_DIRECTORY;
        return false;
      }

      continue;
    } else if (slot == signature::SlotRepSpecific &&
               components.hasRepSpecific) {
      actual = signature::hashData(type, components.repSpecific.data(),
                                   components.repSpecific.size());
    } else if (stored == zero) {
      continue;
    } else {
      return fail(result, "the blob of special slot " + std::to_string(slot) +
                              " is missing");
    }

    if (actual != stored && slot == signature::SlotInfo) {
      fail(result, "Info.plist has been modified");
      result.status = INVALID_INFO_PLIST;
      return false;
    }

    if (actual != stored)
      return fail(result, "special slot " + std::to_string(slot) +
                              " has been modified");
  }

  // A blob in a special slot must be covered by the CodeDirectory.
  for (const blob::Entry &entry : embedded.blobs) {
    if (entry.type > directory.specialSlots.size() &&
        entry.type < signature::SlotAlternateCodeDirectories)
      return fail(result, "the blob of special slot " +
                              std::to_string(entry.type) +
                              " is not covered");
  }

  // The signature covers everything before it.
  if (directory.codeLimit != codeLimit)
    return fail(result, "the code limit is not the start of the signature");

  if (options.quick)
    return true;

  const uint64_t pageSize = directory.getPageSize();
  const uint64_t pages =
      pageSize ? (codeLimit + pageSize - 1) / pageSize : (codeLimit ? 1 : 0);

  if (directory.codeSlots.size() != pages)
    return fail(result, "the number of page hashes is wrong");

  std::vector<util::Bytes> hashes;

  if (!pageHashes(directory, hashes))
    return fail(result, "cannot read the file");

  for (size_t i = 0; i < hashes.size(); ++i) {
    if (hashes[i] != directory.codeSlots[i])
      return fail(result, "page " + std::to_string(i) + " has been modified");
  }

  return true;
}

// A blob in these slots would be compared with the CodeDirectory instead of
// the file that it stands for.
bool checkBlobs(const signature::EmbeddedSignature &embedded, Result &result) {
  for (const blob::Entry &entry : embedded.blobs) {
    switch (entry.type) {
    case signature::SlotInfo:
      fail(result, "the signature contains an Info.plist");
      result.status = INVALID_INFO_PLIST;
      return false;
    case signature::SlotResources:
      fail(result, "the signature contains CodeResources");
      result.status = INVALID_RESOURCE_DIRECTORY;
      return false;
    case signature::SlotApplication:
    case signature::SlotRepSpecific:
      return fail(result, "the signature contains a blob of special slot " +
                              std::to_string(entry.type));
    default:
      break;
    }
  }

  return true;
}

} // unnamed namespace

const char *getMessage(Status status) {
  switch (status) {
  case VALID:
  case NO_ARCHITECTURE:
    break;
  case NOT_SIGNED:
    return "code object is not signed at all";
  case INVALID:
    return "invalid signature (code or signature have been modified)";
  case UNSUPPORTED_SIGNATURE:
    return "invalid or unsupported format for signature";
  case UNTRUSTED:
    return "CSSMERR_TP_NOT_TRUSTED";
  case EXPIRED:
    return "CSSMERR_TP_CERT_EXPIRED";
  case INVALID_INFO_PLIST:
    return "invalid Info.plist (plist or signature have been modified)";
  case INVALID_RESOURCE_DIRECTORY:
    return "invalid resource directory (directory or signature have been "
           "modified)";
  case NO_RESOURCES:
    return "code has no resources but signature indicates they must be "
           "present";
  case WEAK_RESOURCE_RULES:
    return "resource envelope is obsolete (custom omit rules)";
  case WEAK_RESOURCE_ENVELOPE:
    return "resource envelope is obsolete (version 1 signature)";
  case INVALID_RESOURCE_RULES:
    return "invalid resource specification rule(s)";
  case INVALID_SEALED_RESOURCES:
    return "the sealed resource directory is invalid";
  case UNSEALED_ROOT:
    return "unsealed contents present in the bundle root";
  case UNSEALED_FRAMEWORK_ROOT:
    return "unsealed contents present in the root directory of an embedded "
           "framework";
  case BAD_FRAMEWORK_VERSION:
    return "embedded framework contains modified or invalid version";
  case AMBIGUOUS_BUNDLE:
    return "bundle format is ambiguous (could be app or framework)";
  case NOT_REGULAR_FILE:
    return "the main executable or Info.plist must be a regular file (no "
           "symlinks, etc.)";
  case BAD_MAIN_EXECUTABLE:
    return "main executable failed strict validation";
  case UNSUITABLE:
    return "object file format unrecognized, invalid, or unsuitable";
  }

  return nullptr;
}

bool checkSignature(const uint8_t *code, uint64_t codeLimit,
                    const signature::EmbeddedSignature &embedded,
                    const Components &components, const Options &options,
                    Result &result) {
  const PageHashes pages = [code](const signature::CodeDirectory &directory,
                                  std::vector<util::Bytes> &hashes) {
    hashes = signature::hashPages(code, directory.codeLimit,
                                  directory.getPageSize(), directory.hashType);
    return true;
  };

  return checkSignature(pages, codeLimit, embedded, components, options,
                        result);
}

bool checkSignature(const PageHashes &pages, uint64_t codeLimit,
                    const signature::EmbeddedSignature &embedded,
                    const Components &components, const Options &options,
                    Result &result) {
  if (!checkBlobs(embedded, result))
    return false;

  const signature::CodeDirectory &primary = embedded.getPrimary();
  std::set<uint8_t> types;

  for (const signature::CodeDirectory &directory : embedded.directories) {
    if (!types.insert(directory.hashType).second) {
      fail(result, "two CodeDirectories have the same hash type");
      result.status = UNSUPPORTED_SIGNATURE;
      return false;
    }

    if (directory.identifier != primary.identifier ||
        directory.teamID != primary.teamID)
      return fail(result, "the CodeDirectories do not agree");

    if (!checkDirectory(pages, codeLimit, embedded, directory, components,
                        options, result))
      return false;
  }

  VerifiedCode verified;
  const signature::CodeDirectory &best = verify::getBestDirectory(embedded);

  if (!(best.flags & signature::FlagAdhoc)) {
    std::string error;

    if (!options.verifyCMS)
      return fail(result, "the CMS signature cannot be checked");

    const Status status =
        options.verifyCMS(embedded, verified.certificates, error);

    if (status != VALID) {
      fail(result, error);
      result.status = status;
      return false;
    }
  }

  const util::Bytes infoPlistHash =
      best.getSpecialSlot(signature::SlotInfo);

  if (infoPlistHash != util::Bytes(infoPlistHash.size(), 0))
    verified.infoPlist = components.infoPlist;

  verified.embedded = embedded;
  result.verified.push_back(verified);
  return true;
}

} // namespace verify
