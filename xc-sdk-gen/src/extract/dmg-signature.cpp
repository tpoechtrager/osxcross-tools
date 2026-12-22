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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "extract/dmg-signature.h"

#include <ctime>

#include "common/base/util/text.h"
#include "common/codesign/signature/xcode.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/apple-roots.h"
#include "common/formats/archive/xar-signature.h"
#include "extract/index.h"
#include "sdk/path.h"

namespace extract {

namespace {

const std::string Contents = "Xcode.app/Contents/";

// The entries that go into the tarballs: those of the SDKs, and the libc++
// headers and manual pages that are added to them from the toolchain.
bool extracted(const std::string &path) {
  const sdk::Location location = sdk::classify(path);
  return location.kind == sdk::Location::SDK_ENTRY ||
         (location.kind == sdk::Location::TOOLCHAIN &&
          keptToolchainPath(location.rest, false));
}

// Visit only the directories containing the three signed inputs. Keep the
// buffers until the special slots have been checked and the seal parsed.
class Bundle : public image::HfsVisitor {
public:
  explicit Bundle(const image::HfsVolume &volume) : volume(volume) {}

  Action entry(const image::HfsEntry &e) override {
    if (e.type == image::HfsEntry::DIRECTORY)
      return e.path == "Xcode.app" || e.path == "Xcode.app/Contents" ||
                     e.path == Contents + "MacOS" ||
                     e.path == Contents + "_CodeSignature"
                 ? CONTINUE
                 : SKIP;

    if (e.path == Contents + "MacOS/Xcode")
      return read(e, executable, 64u << 20);
    if (e.path == Contents + "Info.plist")
      return read(e, info, 4u << 20);
    if (e.path == Contents + "_CodeSignature/CodeResources")
      return read(e, resources, 256u << 20);
    return CONTINUE;
  }

  util::Bytes executable, info, resources;
  std::string error;

private:
  Action read(const image::HfsEntry &e, util::Bytes &data, size_t limit) {
    if (!data.empty() || e.type != image::HfsEntry::FILE ||
        !e.size || e.size > limit) {
      error = "invalid, duplicate or oversized " + e.path;
      return STOP;
    }

    data.resize(static_cast<size_t>(e.size));
    return volume.readFile(e, 0, data.data(), data.size(), error)
               ? CONTINUE
               : STOP;
  }

  const image::HfsVolume &volume;
};

} // unnamed namespace

bool DmgSeal::open(image::HfsVolume &volume, std::string &message,
                   std::string &error) {
  Bundle bundle(volume);

  if (!volume.walk(bundle, error))
    return false;

  if (!bundle.error.empty()) {
    error = bundle.error;
    return false;
  }

  if (bundle.executable.empty() || bundle.info.empty() ||
      bundle.resources.empty()) {
    error = "missing Xcode.app signature inputs, cannot check the SDKs";
    return false;
  }

  util::Bytes root;

  for (const auto &certificate : archive::getAppleRootCertificates()) {
    if (certificate.fileName == "AppleIncRootCertificate.cer")
      root = certificate.der;
  }

  signature::XcodeSignatureResult result;

  if (!signature::verifyXcodeSignature(bundle.executable, bundle.info,
                                        bundle.resources, root,
                                        std::time(nullptr), result, error)) {
    error = "cannot authenticate Xcode SDKs (Xcode 4.3 to 5.1.1 does "
            "not seal the SDKs): " + error;
    return false;
  }

  if (!signature::parseResourceSeals(bundle.resources, seals, error))
    return false;

  seen.clear();
  archive::XarSignatureResult details;
  details.signer = result.signer;
  details.issuer = result.issuer;
  details.now = result.now;
  details.signerNotAfter = result.signerNotAfter;
  details.issuerNotAfter = result.issuerNotAfter;
  message = archive::describeAppleSignature(details, /*verdict=*/true) +
            ", Xcode " + result.version;
  return true;
}

bool DmgSeal::observe(const image::HfsEntry &entry, std::string &error) {
  if (entry.type == image::HfsEntry::DIRECTORY || !extracted(entry.path))
    return true;

  const signature::ResourceSeal *seal = find(entry.path);

  if (!seal || !seen.insert(seal).second ||
      (seal->symlink ? entry.type != image::HfsEntry::SYMLINK
                     : entry.type != image::HfsEntry::FILE ||
                           seal->digest.empty())) {
    error = "missing, duplicate or incompatible seal for " + entry.path;
    return false;
  }

  return entry.type != image::HfsEntry::FILE || entry.size != 0 ||
         checkFile(entry.path, util::Bytes(), error);
}

bool DmgSeal::complete(std::string &error) const {
  for (const auto &item : seals) {
    if (extracted(Contents + item.first) && !seen.count(&item.second)) {
      error = "missing sealed entry " + item.first;
      return false;
    }
  }

  return true;
}

bool DmgSeal::checkLink(const std::string &path, const std::string &target,
                        std::string &error) const {
  const signature::ResourceSeal *seal = find(path);

  if (seal && seal->symlink && seal->target == target)
    return true;

  error = path + ": symlink does not match CodeResources";
  return false;
}

bool DmgSeal::checkFile(const std::string &path, const util::Bytes &data,
                        std::string &error) const {
  const signature::ResourceSeal *seal = find(path);

  if (seal && !seal->symlink && !seal->digest.empty()) {
    const auto algorithm =
        seal->digest.size() == 32 ? crypto::SHA256 : crypto::SHA1;

    if (util::toString(crypto::hash(algorithm, data)) == seal->digest)
      return true;
  }

  error = path + ": file does not match CodeResources";
  return false;
}

const signature::ResourceSeal *DmgSeal::find(const std::string &path) const {
  if (!util::startsWith(path, Contents))
    return nullptr;

  auto it = seals.find(path.substr(Contents.size()));
  return it == seals.end() ? nullptr : &it->second;
}

} // namespace extract
