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

// libFuzzer target for archive/pkg (see fuzz.cpp for the others): an
// installer package as a structure. The members of the components are found
// (Payload, Scripts, Bom, PackageInfo), their bytes checked against the table
// and read, the cpio archives in the payloads are listed and read to the end
// for every kind of stream (cpio, gzip, xz, bzip2, pbzx), and the signatures
// are inspected with the policies of the installer signers, also with the
// anchor taken from the file for packages of a test authority. The xar target
// reads the same container but not the packages in it, and with Apple's
// roots only. Errors in the input are fine; crashes, hangs and sanitizer
// reports are not.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/crypto/x509/x509.h"
#include "common/formats/archive/cpio.h"
#include "common/formats/archive/pkg.h"
#include "common/formats/archive/source.h"
#include "common/formats/archive/xar-member.h"
#include "common/formats/archive/xar-signature.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/sink.h"

namespace {

// At most 16 MiB are decoded in all, so that a member that expands a lot
// ends early.
const uint64_t DecodeLimit = 16u << 20;

// Counts what is written and fails the write that passes the limit.
class LimitSink : public compress::Sink {
public:
  explicit LimitSink(uint64_t limit) : limit(limit), count(0) {}

  bool write(const uint8_t *, size_t size) override {
    if (size > limit - count)
      return false;

    count += size;
    return true;
  }

  uint64_t limit;
  uint64_t count;
};

// Reads every entry of a cpio archive, and checks that the data adds up.
class CountHandler : public archive::CpioHandler {
public:
  CountHandler() : entries(0), bytes(0), received(0) {}

  Action entry(const archive::CpioEntry &) override {
    received = 0;

    if (++entries > 100000 || bytes > DecodeLimit)
      return STOP;

    return READ_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *, size_t size) override {
    received += size;
    bytes += size;
    return bytes <= DecodeLimit;
  }

  bool entryEnd(const archive::CpioEntry &entry) override {
    if (received != entry.size)
      __builtin_trap();

    return true;
  }

  size_t entries;
  uint64_t bytes;
  uint64_t received;
};

// The anchors of the file itself: all certificates of the signatures but the
// first of each, at the start of the validity of the leaf, or a second after
// the latest end ('expired').
archive::XarTrust trustOfInput(const archive::XarReader &reader,
                               bool expired) {
  std::vector<util::Bytes> anchors;
  int64_t time = 0;

  for (const archive::XarSignature &signature : reader.signatureElements()) {
    for (size_t i = 0; i < signature.certificates.size(); ++i) {
      const util::Bytes &der = signature.certificates[i];
      x509::Certificate certificate;
      std::string error;

      if (!x509::parseCertificate(der, certificate, error))
        continue;

      const int64_t notAfter = certificate.notAfter;
      time = std::max(time, !expired ? certificate.notBefore
                                     : notAfter + (notAfter < INT64_MAX));

      if (i > 0)
        anchors.push_back(der);
    }
  }

  return archive::getInstallerTrust(time, anchors);
}

void checkSignatures(const archive::XarReader &reader) {
  std::string error;
  archive::XarSignatureDetail detail;
  archive::inspectXarSignature(reader, archive::getInstallerTrust(1800000000),
                               detail, error);

  for (bool expired : {false, true}) {
    archive::XarSignatureDetail inspected;
    const archive::XarTrust trust = trustOfInput(reader, expired);
    const archive::XarSignatureStatus status =
        archive::inspectXarSignature(reader, trust, inspected, error);
    archive::XarSignatureResult result;

    // Both functions give the same verdict.
    if ((archive::verifyXarSignature(reader, trust, result, error) ==
         archive::XAR_SIGNATURE_VALID) !=
        (status == archive::XAR_SIGNATURE_VALID))
      __builtin_trap();

    if (status == archive::XAR_SIGNATURE_VALID) {
      archive::describeXarSignature(inspected.result, /*verdict=*/true);
      archive::describeXarSignature(inspected.result, /*verdict=*/false);

      if (inspected.path.empty() || inspected.policy.empty() ||
          !(inspected.rsaValid || (inspected.cmsValid && inspected.timestamp &&
                                   inspected.timestampTrusted)))
        __builtin_trap();
    }
  }
}

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  archive::MemorySource source(data, size);
  archive::XarReader reader;
  std::string error;

  if (!reader.open(source, error))
    return 0;

  // The members of the components are what isComponentMember() says.
  const char *const names[] = {"Payload", "Scripts", "Bom", "PackageInfo"};

  for (const char *name : names) {
    std::vector<const archive::XarFile *> expected;

    for (const archive::XarFile &file : reader.files()) {
      if (archive::isComponentMember(file, name)) {
        const std::string member = name;

        if (file.type != "file" || !file.hasData ||
            file.path.size() < member.size() ||
            file.path.compare(file.path.size() - member.size(),
                              std::string::npos, member) != 0)
          __builtin_trap();

        expected.push_back(&file);
      }
    }

    if (archive::findComponentMembers(reader, name) != expected)
      __builtin_trap();
  }

  std::vector<const archive::XarFile *> payloads;

  for (const archive::XarFile &file : reader.files()) {
    if (archive::isComponentMember(file, "Payload") ||
        archive::isComponentMember(file, "LargeSegmentedPayload"))
      payloads.push_back(&file);
  }

  if (archive::findPayloads(reader) != payloads)
    __builtin_trap();

  // Every member: the links, the stored bytes and the decoded content.
  uint64_t decoded = 0;
  archive::MemberChecks checks;

  for (const archive::XarFile &file : reader.files()) {
    archive::findLinkData(reader, file);
    archive::findStrictLinkData(reader, file, error);

    if (!file.hasData || decoded > DecodeLimit)
      continue;

    archive::checkMember(reader, source, file, checks, error);
    LimitSink sink(DecodeLimit - decoded);
    archive::readMember(reader, file, sink, checks, error);
    decoded += sink.count;
  }

  // The cpio archives in the Payload and Scripts members, of every kind.
  std::vector<const archive::XarFile *> parts =
      archive::findComponentMembers(reader, "Scripts");

  for (const archive::XarFile *payload : archive::findPayloads(reader))
    parts.push_back(payload);

  for (const archive::XarFile *part : parts) {
    uint64_t offset, length;

    if (reader.dataRange(*part, offset, length, error))
      archive::probePayload(archive::SliceSource(source, offset, length));

    CountHandler handler;
    const bool ok = archive::readPayload(reader, *part, handler, error);

    if (!ok && error.empty())
      __builtin_trap();

    // The names are those of the entries that the full read saw, if it
    // saw few and did not stop at a limit.
    size_t names = 0;
    archive::listPayload(
        reader, *part, [&names](const std::string &) { return ++names < 1000; },
        error);

    if (ok && handler.entries <= 1000 && handler.bytes <= DecodeLimit &&
        names != handler.entries)
      __builtin_trap();
  }

  checkSignatures(reader);
  return 0;
}
