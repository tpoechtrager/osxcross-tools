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

// libFuzzer targets for the parsers of codesign. Each target is built into
// a program of its own (see Makefile), with -DFUZZ_TARGET_<NAME>. Errors in
// the input are fine; crashes, hangs and sanitizer reports are not.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "bundle/bundle.h"
#include "bundle/resources.h"
#include "common/crypto/cms/cms.h"
#include "common/plist/plist.h"
#include "common/crypto/der/der.h"
#include "display/display.h"
#include "dmg/dmg.h"
#include "common/http/http.h"
#include "identity/identity.h"
#include "policy/names.h"
#include "common/macho/edit.h"
#include "common/macho/file.h"
#include "common/macho/image.h"
#include "common/codesign/requirements/requirements.h"
#include "sign/dmg.h"
#include "sign/exec-segment.h"
#include "sign/macho.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/slots.h"
#include "common/codesign/signature/code-directory.h"
#include "common/codesign/signature/embedded.h"
#include "common/codesign/signature/entitlements.h"
#include "verify/dmg.h"
#include "verify/macho.h"
#include "common/util/regex.h"
#include "verify/signature.h"
#include "common/crypto/x509/pkcs12.h"
#include "common/crypto/x509/x509.h"

namespace {

// Each target uses only some of the helpers.
#define FUZZ_UNUSED __attribute__((unused))

// Walks the elements, and into the constructed ones, up to a depth that
// keeps the recursion small.
FUZZ_UNUSED void walkDER(const uint8_t *data, size_t size, int depth) {
  der::Reader reader(data, size);
  der::Element element;

  while (reader.next(element)) {
    int64_t number;
    std::string text;
    util::Bytes bytes;
    der::parseInteger(element, number);
    der::parseUnsigned(element, bytes);
    der::parseOID(element, text);
    der::parseTime(element, number);
    der::parseString(element, text);

    if ((element.tag & der::Constructed) && depth < 16)
      walkDER(element.content, element.size, depth + 1);
  }
}

// Everything that reads an embedded signature.
FUZZ_UNUSED void readSignature(const util::Bytes &data) {
  signature::EmbeddedSignature embedded;
  std::string error;

  if (!signature::parseEmbeddedSignature(data.data(), data.size(), embedded,
                                         error))
    return;

  display::Description description;
  display::describe(description, macho::Image(), embedded, 4);
  identity::getCertificates(embedded);

  if (const blob::Entry *set =
          blob::find(embedded.blobs, signature::SlotRequirements)) {
    std::string text;
    requirements::decompile(set->payload, text, error);
  }

  verify::Options options;
  options.verifyCMS = identity::verifyCMS;
  verify::Components components;
  verify::Result result;
  const util::Bytes code(4096, 0x5a);
  verify::checkSignature(code.data(), code.size(), embedded, components,
                         options, result);
}

// Everything that reads a thin or universal Mach-O file, and the edits that
// make room for a signature.
FUZZ_UNUSED void readMachO(const util::Bytes &data) {
  macho::Container container;
  std::string error;

  if (!macho::parseContainer(data, container, error))
    return;

  macho::getSliceOrder(container, true);
  verify::Options options;
  options.verifyCMS = identity::verifyCMS;
  verify::verifyMachO(data, options);

  for (const macho::Slice &entry : container.slices) {
    util::Bytes slice(
        data.begin() + static_cast<ptrdiff_t>(entry.offset),
        data.begin() + static_cast<ptrdiff_t>(entry.offset + entry.size));
    macho::Image image;
    signature::EmbeddedSignature embedded;

    if (!macho::parseImage(slice, image, error))
      continue;

    if (signature::readEmbeddedSignature(slice, image, embedded, error)) {
      display::Description description;
      display::describe(description, image, embedded, 4);
    }

    uint32_t offset = 0;
    util::Bytes copy = slice;
    macho::reserveSignature(copy, 4096, offset, error);
    copy = slice;
    macho::removeSignature(copy, error);
  }

  util::Bytes copy = data;
  sign::Options signOptions;
  signOptions.force = true;
  sign::signMachO(copy, "fuzz", signOptions, error);
  copy = data;
  sign::removeMachOSignature(copy, error);
}

FUZZ_UNUSED void readDiskImage(const util::Bytes &data) {
  dmg::Image image;
  signature::EmbeddedSignature embedded;
  std::string error;

  if (!dmg::parseImage(data, image, error))
    return;

  verify::Options options;
  options.verifyCMS = identity::verifyCMS;
  verify::verifyDiskImage(data, options);

  if (dmg::readDiskImageSignature(data, image, embedded, error))
    display::describe(display::Description(), macho::Image(), embedded, 4);

  util::Bytes copy = data;
  sign::Options signOptions;
  signOptions.force = true;
  sign::signDiskImage(copy, "fuzz.dmg", signOptions, error);
}

void fuzz(const util::Bytes &data) {
  std::string error;
  const std::string text(data.begin(), data.end());

#if defined(FUZZ_TARGET_DER)
  walkDER(data.data(), data.size(), 0);
  util::Bytes converted;

  if (der::convertBER(data, converted))
    walkDER(converted.data(), converted.size(), 0);
#elif defined(FUZZ_TARGET_X509)
  std::vector<std::pair<std::string, util::Bytes>> blocks;

  if (x509::parsePEM(text, blocks, error)) {
    for (const auto &block : blocks) {
      x509::Certificate certificate;
      x509::PrivateKey key;
      x509::parseCertificate(block.second, certificate, error);
      x509::parsePrivateKey(block.second, key, error);
    }
  }

  x509::Certificate certificate;
  x509::PrivateKey key;

  if (x509::parseCertificate(data, certificate, error)) {
    x509::isSignedBy(certificate, certificate, error);
    x509::matches(key, certificate);
    x509::getFingerprint(certificate);
  }

  if (x509::parsePrivateKey(data, key, error))
    x509::matches(key, certificate);

  x509::KeyFile contents;

  if (x509::readKeyFile(data, "", contents, error) == x509::PKCS12_OK)
    x509::buildIdentities(contents);
#elif defined(FUZZ_TARGET_PKCS12)
  std::vector<util::Bytes> keys, certificates;
  x509::readPKCS12(data, "", keys, certificates, error);
  x509::readPKCS12(data, "fuzz", keys, certificates, error);
#elif defined(FUZZ_TARGET_CMS)
  cms::SignedData signedData;
  util::Bytes converted;
  const util::Bytes content(20, 0x11);
  cms::parse(data, signedData, error);
  cms::verify(data, content, signedData, error);

  if (der::convertBER(data, converted))
    cms::parse(converted, signedData, error);

  int64_t status;
  util::Bytes token;
  cms::parseTimestampResponse(data, status, token);
  cms::TimestampToken result;
  cms::verifyTimestampToken(data, content, util::Bytes(), result, error);
  cms::verifyTimestampToken(token, content, util::Bytes(1, 7), result, error);
#elif defined(FUZZ_TARGET_REQUIREMENTS)
  util::Bytes blob;
  std::string decompiled;

  if (requirements::compile(text, blob, error))
    requirements::decompile(blob, decompiled, error);

  // The input as a compiled requirement, as a set, and as a blob of a
  // signature.
  std::vector<blob::Entry> entries;
  requirements::parseSet(data, entries, error);
  requirements::decompile(data, decompiled, error);

  plist::Value info, entitlements;
  plist::parse("<plist><dict><key>a</key><string>b</string></dict></plist>",
               info);
  plist::parse("<plist><dict><key>a</key><true/></dict></plist>",
               entitlements);
  requirements::Context context;
  context.identifier = "com.example.fuzz";
  context.cdHash = util::Bytes(20, 0x33);
  context.infoPlist = &info;
  context.entitlements = &entitlements;
  requirements::Certificate certificate;
  certificate.der = util::Bytes(8, 0x44);
  certificate.subject["CN"] = "fuzz";
  certificate.subject["OU"] = "ABCDE12345";
  certificate.extensions.insert("1.2.840.113635.100.6.1.13");
  context.certificates.push_back(certificate);
  context.certificates.push_back(certificate);
  bool satisfied;
  requirements::evaluate(data, context, satisfied, error);

  if (!blob.empty())
    requirements::evaluate(blob, context, satisfied, error);
#elif defined(FUZZ_TARGET_ENTITLEMENTS)
  util::Bytes encoded;
  plist::Value value;

  if (signature::encodeEntitlements(text, encoded, error))
    signature::decodeEntitlements(encoded, value, error);

  if (signature::decodeEntitlements(data, value, error)) {
    display::formatEntitlements(value);
    display::formatEntitlementsXML(value);
  }

  sign::getExecSegFlags(text);
#elif defined(FUZZ_TARGET_SUPERBLOB)
  readSignature(data);
  std::vector<blob::Entry> entries;

  for (const blob::Profile *profile :
       {&blob::SuperBlobProfile, &blob::RequirementSetProfile}) {
    for (uint32_t magic : {blob::MagicEmbeddedSignature,
                           blob::MagicDetachedSignature,
                           blob::MagicRequirements}) {
      if (blob::parseSuperBlob(data.data(), data.size(), magic, *profile,
                               entries, error)) {
        for (const blob::Entry &entry : entries)
          blob::getMagic(entry.payload);
      }
    }
  }
#elif defined(FUZZ_TARGET_CODEDIRECTORY)
  signature::CodeDirectory directory;
  uint32_t flags;
  policy::parseFlags(text, flags, error);

  if (signature::parseCodeDirectory(data, directory, error)) {
    directory.encode();
    directory.getSpecialSlot(1);
    directory.getPageSize();
    signature::getCDHash(data, directory.hashType);
    policy::getFlagNames(directory.flags);
  }
#elif defined(FUZZ_TARGET_MACHO)
  readMachO(data);
#elif defined(FUZZ_TARGET_DMG)
  readDiskImage(data);
#elif defined(FUZZ_TARGET_RESOURCES)
  // A bundle that does not exist: the stored rules and files are parsed
  // and compiled, and the walk finds nothing.
  bundle::Bundle bundle;
  bundle.root = "/nonexistent-osxcross-fuzz/a.app";
  bundle.contentDir = bundle.root;
  std::vector<std::string> problems;
  const bundle::NestedCodeInfo nested = [](const std::string &, util::Bytes &,
                                           std::string &, std::string &) {
    return false;
  };
  bundle::checkCodeResources(bundle, data, nested, problems, error);
#elif defined(FUZZ_TARGET_REGEX)
  // The pattern, a line feed and the text to search.
  const size_t split = text.find('\n');
  util::Regex regex;

  if (regex.compile(text.substr(0, split)) && split != std::string::npos)
    regex.search(text.substr(split + 1));
#elif defined(FUZZ_TARGET_HTTP)
  http::URL url;
  http::parseURL(text, url);
#else
#error "define FUZZ_TARGET_<NAME>"
#endif
}

} // unnamed namespace

// The name is the one that libFuzzer calls.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  fuzz(util::Bytes(data, data + size));
  return 0;
}
