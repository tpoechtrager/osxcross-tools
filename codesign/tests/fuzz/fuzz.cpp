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
// files and disk images, signatures, requirements, certificates and CMS
// signatures. The sanitizers of the test build turn memory errors into
// failures. The random numbers have fixed seeds, so a failure can be
// repeated.

#include <random>

#include "common/crypto/cms/cms.h"
#include "display/display.h"
#include "dmg/dmg.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/macho-fixtures.h"
#include "common/tests/harness/openssl.h"
#include "identity/identity.h"
#include "identity/keychain.h"
#include "common/formats/macho/file.h"
#include "common/formats/macho/image.h"
#include "requirements/requirements.h"
#include "sign/dmg.h"
#include "sign/macho.h"
#include "signature/embedded.h"
#include "test-framework/files.h"
#include "test-framework/test.h"
#include "verify/dmg.h"
#include "verify/macho.h"
#include "common/crypto/x509/x509.h"

namespace {

// Changes 1 to 8 bytes, or cuts the data, or inserts bytes.
util::Bytes mutate(const util::Bytes &input, std::mt19937 &random) {
  util::Bytes data = input;

  if (data.empty())
    return data;

  std::uniform_int_distribution<size_t> position(0, data.size() - 1);

  switch (random() % 4) {
  case 0:
    data.resize(position(random));
    break;
  case 1:
    data.insert(data.begin() + static_cast<ptrdiff_t>(position(random)),
                static_cast<uint8_t>(random()));
    break;
  default:
    for (unsigned n = 1 + random() % 8; n; --n)
      data[position(random)] = static_cast<uint8_t>(random());

    break;
  }

  return data;
}

// Runs everything that reads signed Mach-O files.
void readEverything(const util::Bytes &data) {
  macho::Container container;
  std::string error;

  if (!macho::parseContainer(data, container, error))
    return;

  verify::Options options;
  options.verifyCMS = identity::verifyCMS;
  verify::verifyMachO(data, options);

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

    if (const signature::BlobEntry *set =
            embedded.findBlob(signature::SlotRequirements))
      requirements::decompile(set->blob, text, error);

    identity::getCertificates(embedded);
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
  verify::verifyDiskImage(data, options);

  if (signature::readDiskImageSignature(data, image, embedded, error)) {
    display::Description description;
    display::describe(description, macho::Image(), embedded, 4);
    identity::getCertificates(embedded);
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
  REQUIRE(requirements::compile("designated => identifier a and info[b] "
                                "absent",
                                options.requirements, error));

  for (const char *name : {"arm64-exe", "universal3", "x86_64-versionmin"}) {
    util::Bytes data = harness::readMachO(name);
    REQUIRE(sign::signMachO(data, name, options, error));

    for (int i = 0; i < 300; ++i)
      readEverything(mutate(data, random));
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
    const util::Bytes mutated = mutate(tail, random);
    changed.insert(changed.end(), mutated.begin(), mutated.end());
    readDiskImage(changed);
  }
}

TEST("damaged signatures with a certificate") {
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  x509::Identity found;
  std::string error;
  REQUIRE(identity::findIdentity(pki.identityPEM, {}, found, error));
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
    util::Bytes der = mutate(found.chain.front().der, random);
    x509::parseCertificate(der, certificate, error);
    x509::PrivateKey key;
    x509::parsePrivateKey(der, key, error);
    cms::parse(mutate(der, random), signedData, error);
  }
}

TEST("random requirement blobs and text") {
  std::mt19937 random(3);
  util::Bytes blob;
  std::string error, text;
  REQUIRE(requirements::compile(
      "designated => identifier \"a\" and (anchor apple generic or "
      "certificate leaf[subject.OU] = X) and ! info[k] ~ v host => "
      "certificate 1[field.1.2.3] exists and cdhash H\"00\"",
      blob, error));
  requirements::Context context;

  for (int i = 0; i < 2000; ++i) {
    const util::Bytes changed = mutate(blob, random);
    requirements::decompile(changed, text, error);
    std::vector<std::pair<uint32_t, util::Bytes>> set;
    bool satisfied = false;

    if (requirements::parseSet(changed, set, error)) {
      for (const auto &entry : set)
        requirements::evaluate(entry.second, context, satisfied, error);
    }
  }

  const std::string source = "identifier \"a\" and (info[x] = \"*y\" or "
                             "certificate 2[policy.1.2] absent)";

  for (int i = 0; i < 2000; ++i) {
    const util::Bytes changed = mutate(util::toBytes(source), random);
    requirements::compile(util::toString(changed), blob, error);
  }
}

TEST("damaged PKCS#12 files") {
  // Without MAC, every change reaches the decryption and the bags.
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  const std::string path = ut::tmpDir() + "/nomac.p12";
  harness::runOpenSSL({"pkcs12", "-export", "-inkey", pki.leafKey, "-in",
                       pki.leafPEM, "-certfile", pki.intermediatePEM,
                       "-nomac", "-legacy", "-out", path, "-passout",
                       "pass:secret"});
  std::string withoutMAC, withMAC;
  REQUIRE(ut::readFile(path, withoutMAC));
  REQUIRE(ut::readFile(pki.identityP12, withMAC));
  std::mt19937 random(4);

  for (int i = 0; i < 300; ++i) {
    for (const std::string &original : {withoutMAC, withMAC}) {
      x509::KeyFile contents;
      std::string error;
      x509::readKeyFile(mutate(util::toBytes(original), random), "secret",
                        contents, error);
    }
  }
}
