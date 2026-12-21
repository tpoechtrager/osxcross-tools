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

#include "common/codesign/signature/xcode.h"

#include <algorithm>

#include "common/base/macho/file.h"
#include "common/base/plist/plist.h"
#include "common/codesign/signature/embedded.h"
#include "common/crypto/cms/cms.h"
#include "common/crypto/trust/chain.h"

namespace signature {

const char AppleCodeSigningCA[] =
    "5bdab1288fc16892fef50c658db54f1e2e19cf8f71cc55f77de2b95e051e2562";

namespace {

bool readSignature(const util::Bytes &executable, EmbeddedSignature &embedded,
                   std::string &error) {
  macho::Container container;

  if (!macho::parseContainer(executable, container, error))
    return false;

  if (container.slices.empty()) {
    error = "the Xcode executable has no architecture";
    return false;
  }

  const macho::Slice &first = container.slices.front();
  const uint8_t *slice = executable.data() + first.offset;
  macho::Image image;

  if (!macho::parseImage(slice, first.size, image, error))
    return false;

  if (!image.hasSignature) {
    error = "the Xcode executable has no code signature";
    return false;
  }

  return parseEmbeddedSignature(slice + image.signatureOffset,
                                image.signatureSize, embedded, error);
}

bool checkSeal(const CodeDirectory &directory, uint32_t slot,
               const util::Bytes &bytes) {
  const util::Bytes expected = directory.getSpecialSlot(slot);
  return !expected.empty() &&
         hashData(directory.hashType, bytes.data(), bytes.size()) == expected;
}

} // unnamed namespace

bool verifyXcodeSignature(const util::Bytes &executable,
                          const util::Bytes &info,
                          const util::Bytes &resources,
                          const util::Bytes &root, int64_t now,
                          XcodeSignatureResult &result, std::string &error,
                          const std::string &intermediate) {
  EmbeddedSignature embedded;

  if (!readSignature(executable, embedded, error))
    return false;

  cms::SignedData data;

  if (!cms::verifyDirect(embedded.getCMS(), embedded.directoryBlobs.front(),
                         data, error))
    return false;

  trust::Policy policy;
  policy.time = now;
  policy.allowExpired = true;
  policy.extendedKeyUsage = "1.3.6.1.5.5.7.3.3";
  policy.signerExtensions.push_back("1.2.840.113635.100.6.22");
  policy.intermediateFingerprints.push_back(intermediate);
  std::vector<x509::Certificate> path;

  if (!trust::verifyChain(data.chain.front(), data.certificates, {root},
                          policy, path, error))
    return false;

  if (path.size() != 3 || path.front().commonName != "Software Signing") {
    error = "expected the Software Signing certificate and one intermediate";
    return false;
  }

  const CodeDirectory &directory = embedded.getPrimary();

  if (directory.identifier != "com.apple.dt.Xcode") {
    error = "the signed identifier is not Xcode's";
    return false;
  }

  if (!checkSeal(directory, SlotInfo, info)) {
    error = "Info.plist does not match the CodeDirectory";
    return false;
  }

  if (!checkSeal(directory, SlotResources, resources)) {
    error = "CodeResources does not match the CodeDirectory";
    return false;
  }

  plist::Value bundle;

  if (!plist::parse(util::toString(info), bundle) ||
      std::count(bundle.keys.begin(), bundle.keys.end(),
                 "CFBundleIdentifier") != 1 ||
      !bundle["CFBundleIdentifier"].isString() ||
      bundle["CFBundleIdentifier"].string != directory.identifier) {
    error = "invalid Xcode bundle identifier in Info.plist";
    return false;
  }

  const std::string &version = bundle["CFBundleShortVersionString"].string;

  if (std::count(bundle.keys.begin(), bundle.keys.end(),
                 "CFBundleShortVersionString") != 1 ||
      !bundle["CFBundleShortVersionString"].isString() || version.empty() ||
      version.front() == '.' || version.back() == '.' ||
      version.find("..") != std::string::npos ||
      version.find_first_not_of("0123456789.") != std::string::npos) {
    error = "invalid Xcode version in Info.plist";
    return false;
  }

  result.signer = path[0].commonName;
  result.issuer = path[1].commonName;
  result.now = now;
  result.signerNotAfter = path[0].notAfter;
  result.issuerNotAfter = path[1].notAfter;
  result.version = version;
  return true;
}

} // namespace signature
