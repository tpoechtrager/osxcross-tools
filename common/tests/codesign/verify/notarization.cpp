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

#include "common/codesign/verify/notarization.h"

#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/embedded.h"
#include "common/codesign/signature/slots.h"
#include "test-framework/test.h"

namespace {

// The code with an ad hoc signature of these hash types, checked.
verify::Result makeChecked(const std::vector<uint8_t> &hashTypes) {
  const util::Bytes code(100, 0x42);
  std::vector<blob::Entry> entries;

  for (size_t i = 0; i < hashTypes.size(); ++i) {
    signature::CodeDirectory directory;
    directory.version = signature::VersionBase;
    directory.flags = signature::FlagAdhoc;
    directory.identifier = "x";
    directory.hashType = hashTypes[i];
    directory.codeLimit = code.size();
    directory.codeSlots = signature::hashPages(code.data(), code.size(), 0,
                                               hashTypes[i]);
    const uint32_t slot =
        i == 0 ? signature::SlotCodeDirectory
               : signature::SlotAlternateCodeDirectories +
                     static_cast<uint32_t>(i - 1);
    entries.push_back({slot, directory.encode()});
  }

  const util::Bytes data = blob::makeSuperBlob(
      blob::MagicEmbeddedSignature, entries);
  signature::EmbeddedSignature embedded;
  std::string error;
  REQUIRE(signature::parseEmbeddedSignature(data.data(), data.size(),
                                            embedded, error));
  verify::Result result;
  REQUIRE(verify::checkSignature(code.data(), code.size(), embedded,
                                 verify::Components(), verify::Options(),
                                 result));
  return result;
}

// A ticket with one entry for each of these directories of 'result'.
ticket::Ticket name(const verify::Result &result,
                    const std::vector<size_t> &directories) {
  ticket::Ticket ticket;

  for (size_t i : directories) {
    const signature::EmbeddedSignature &embedded =
        result.verified[0].getSignature();
    const uint8_t type = embedded.directories[i].hashType;
    ticket::Entry entry;
    entry.algorithm = signature::getHashAlgorithm(type);
    entry.hash = signature::getCDHash(embedded.directoryBlobs[i], type);
    entry.hash.resize(20);
    ticket.entries.push_back(entry);
  }

  return ticket;
}

} // unnamed namespace

TEST("a ticket has to name the best CodeDirectory") {
  const verify::Result result = makeChecked(
      {signature::HashTypeSHA1, signature::HashTypeSHA256});
  std::vector<std::string> unnamed;
  std::string error;

  CHECK(verify::checkTicketCoverage(name(result, {0, 1}), result.verified,
                                    unnamed, error));
  CHECK(unnamed.empty());

  // Without the SHA-1 directory: reported, but enough.
  CHECK(verify::checkTicketCoverage(name(result, {1}), result.verified,
                                    unnamed, error));
  CHECK_EQ(unnamed.size(), 1u);

  unnamed.clear();
  CHECK(!verify::checkTicketCoverage(name(result, {0}), result.verified,
                                     unnamed, error));
  CHECK_CONTAINS(error, "not for this code");
  CHECK(!verify::checkTicketCoverage(name(result, {}), result.verified,
                                     unnamed, error));
}

TEST("every signature has to be named, and only SHA-1 and SHA-256 can be") {
  const verify::Result first = makeChecked({signature::HashTypeSHA256});
  verify::Result both = makeChecked({signature::HashTypeSHA1});
  both.verified.push_back(first.verified[0]);
  std::vector<std::string> unnamed;
  std::string error;

  CHECK(!verify::checkTicketCoverage(name(first, {0}), both.verified, unnamed,
                                     error));
  CHECK(!verify::checkTicketCoverage(name(first, {0}),
                                     std::vector<verify::VerifiedCode>(),
                                     unnamed, error));

  const verify::Result sha384 = makeChecked(
      {signature::HashTypeSHA256, signature::HashTypeSHA384});
  CHECK(!verify::checkTicketCoverage(name(sha384, {0}), sha384.verified,
                                     unnamed, error));
  CHECK_CONTAINS(error, "hash type 4");
}
