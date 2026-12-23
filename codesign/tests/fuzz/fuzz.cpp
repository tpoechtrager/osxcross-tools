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

// Damaged input must give errors, never crashes: random changes to signed
// files and disk images, and to the signatures, certificates and CMS
// signatures in them. The sanitizers of the test build turn memory errors
// into failures. The random numbers have fixed seeds, so a failure can be
// repeated. The random requirements and PKCS#12 files are in
// common/tests/codesign/requirements/random.cpp and
// common/tests/crypto/x509/damaged-pkcs12.cpp.

#include <random>

#include "common/crypto/cms/cms.h"
#include "display/display.h"
#include "dmg/dmg.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/macho-fixtures.h"
#include "common/tests/harness/mutate.h"
#include "identity/identity.h"
#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "common/codesign/requirements/requirements.h"
#include "sign/dmg.h"
#include "sign/macho.h"
#include "common/codesign/signature/embedded.h"
#include "test-framework/files.h"
#include "test-framework/test.h"
#include "verify/dmg.h"
#include "verify/macho.h"
#include "verify/requirement.h"
#include "common/crypto/x509/x509.h"

namespace {

void checkRequirements(const verify::Result &result) {
  for (const verify::VerifiedCode &code : result.verified) {
    plist::Value infoPlist, entitlements;
    const requirements::Context context =
        verify::makeContext(code, infoPlist, entitlements);
    util::Bytes requirement;
    bool isExplicit = false, satisfied = false;
    std::string error;

    if (verify::getDesignatedRequirement(code.getSignature(), requirement,
                                         isExplicit, error))
      requirements::evaluate(requirement, context, satisfied, error);
  }
}

// Runs everything that reads signed Mach-O files.
void readEverything(const util::Bytes &data) {
  macho::Container container;
  std::string error;

  if (!macho::parseContainer(data, container, error))
    return;

  verify::Options options;
  options.verifyCMS = identity::verifyCMS;
  checkRequirements(verify::verifyMachO(data, options));

  for (const macho::Slice &entry : container.slices) {
    const util::Bytes slice(
        data.begin() + static_cast<ptrdiff_t>(entry.offset),
        data.begin() + static_cast<ptrdiff_t>(entry.offset + entry.size));
    macho::Image image;
    signature::EmbeddedSignature embedded;

    if (!macho::parseImage(slice, image, error) ||
        !signature::readEmbeddedSignature(slice, image, embedded, error))
      continue;

    display::Description description;
    display::describe(description, image, embedded, 4);
    std::string text;

    if (const blob::Entry *set =
            blob::find(embedded.blobs, signature::SlotRequirements))
      requirements::decompile(set->payload, text, error);
  }

  util::Bytes copy = data;
  sign::Options signOptions;
  signOptions.force = true;
  signOptions.preserve = sign::PreserveIdentifier | sign::PreserveFlags |
                         sign::PreserveEntitlements |
                         sign::PreserveRequirements | sign::PreserveRuntime;
  sign::signMachO(copy, "fuzz", signOptions, error);
  copy = data;
  sign::removeMachOSignature(copy, error);
}

// Runs everything that reads signed disk images.
void readDiskImage(const util::Bytes &data) {
  dmg::Image image;
  signature::EmbeddedSignature embedded;
  std::string error;

  if (!dmg::parseImage(data, image, error))
    return;

  verify::Options options;
  options.verifyCMS = identity::verifyCMS;
  checkRequirements(verify::verifyDiskImage(data, options));

  if (dmg::readDiskImageSignature(data, image, embedded, error)) {
    display::Description description;
    display::describe(description, macho::Image(), embedded, 4);
  }

  util::Bytes copy = data;
  sign::Options signOptions;
  signOptions.force = true;
  signOptions.preserve = sign::PreserveIdentifier | sign::PreserveFlags |
                         sign::PreserveEntitlements |
                         sign::PreserveRequirements;
  signOptions.forceLibraryEntitlements = true;
  sign::signDiskImage(copy, "fuzz.dmg", signOptions, error);
}

} // unnamed namespace

TEST("damaged signed Mach-O files") {
  std::mt19937 random(1);
  sign::Options options;
  options.hasEntitlements = true;
  options.entitlements = "<plist><dict><key>a</key><true/></dict></plist>";
  options.hasRequirements = true;
  std::string error;
  options.requirements = [](const std::string &, util::Bytes &set,
                            std::string &message) {
    return requirements::compile("designated => identifier a and info[b] "
                                 "absent",
                                 set, message);
  };

  for (const char *name : {"arm64-exe", "universal3", "x86_64-versionmin"}) {
    util::Bytes data = harness::readMachO(name);
    REQUIRE(sign::signMachO(data, name, options, error));

    for (int i = 0; i < 300; ++i)
      readEverything(harness::mutateBytes(data, random));
  }
}

TEST("damaged signed disk images") {
  std::mt19937 random(2);
  sign::Options options;
  options.hasEntitlements = true;
  options.entitlements = "<plist><dict><key>a</key><true/></dict></plist>";
  options.forceLibraryEntitlements = true;
  options.hashTypes = {signature::HashTypeSHA1, signature::HashTypeSHA256};
  std::string content, error;
  REQUIRE(ut::readFile(harness::dataPath("dmg/small.dmg"), content));
  util::Bytes data = util::toBytes(content);
  REQUIRE(sign::signDiskImage(data, "small.dmg", options, error));

  // The changes go into the signature and the trailer.
  const size_t keep = data.size() - 1500;
  const util::Bytes head(data.begin(),
                         data.begin() + static_cast<ptrdiff_t>(keep));
  const util::Bytes tail(data.begin() + static_cast<ptrdiff_t>(keep),
                         data.end());

  for (int i = 0; i < 1000; ++i) {
    util::Bytes changed = head;
    const util::Bytes mutated = harness::mutateBytes(tail, random);
    changed.insert(changed.end(), mutated.begin(), mutated.end());
    readDiskImage(changed);
  }
}

TEST("damaged signatures with a certificate") {
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  x509::Identity found;
  std::string error;
  REQUIRE(identity::findIdentity(pki.identityPEM, {},
                                identity::getLookupPolicy(), found, error));
  const identity::CertificateSigner signer(found, 0);
  sign::Options options;
  options.signer = &signer;
  util::Bytes data = harness::readMachO("arm64-exe");
  REQUIRE(sign::signMachO(data, "tool", options, error));
  std::mt19937 random(2);

  // Most changes in the signature: the CMS blob is at its end.
  macho::Image image;
  REQUIRE(macho::parseImage(data, image, error));

  for (int i = 0; i < 300; ++i) {
    util::Bytes changed = data;
    const size_t offset =
        image.signatureOffset + random() % image.signatureSize;
    changed[offset] = static_cast<uint8_t>(random());
    readEverything(changed);
  }

  for (int i = 0; i < 300; ++i) {
    x509::Certificate certificate;
    cms::SignedData signedData;
    util::Bytes der = harness::mutateBytes(found.chain.front().der, random);
    x509::parseCertificate(der, certificate, error);
    x509::PrivateKey key;
    x509::parsePrivateKey(der, key, error);
    cms::parse(harness::mutateBytes(der, random), signedData, error);
  }
}
