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

#include "common/tests/harness/tickets.h"

#include "common/crypto/crypto.h"
#include "common/crypto/der/der.h"
#include "common/crypto/x509/x509.h"
#include "common/tests/harness/certificates.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

namespace {

void appendLE(util::Bytes &bytes, uint64_t value, int size) {
  for (int i = 0; i < size; ++i)
    bytes.push_back(static_cast<uint8_t>(value >> (8 * i)));
}

void appendXarRecord(util::Bytes &bytes, uint16_t type,
                     const util::Bytes &data) {
  util::append(bytes, data);
  util::append(bytes, std::string("t8lr"));
  appendLE(bytes, 1, 2);
  appendLE(bytes, type, 2);
  appendLE(bytes, data.size(), 4);
  appendLE(bytes, 0, 4);
}

} // unnamed namespace

const char *const TicketSignerExtension =
    "1.2.840.113635.100.6.1.30=ASN1:NULL\n";
const char *const TicketCAExtension = "1.2.840.113635.100.6.2.17=ASN1:NULL\n";

TicketAuthority makeTicketAuthority(const std::string &name,
                                    const std::string &signerExtension,
                                    const std::string &intermediateExtension,
                                    const std::string &days) {
  const std::string ca = "basicConstraints=critical,CA:TRUE\n"
                         "keyUsage=critical,keyCertSign,cRLSign\n";
  const std::vector<std::string> none;
  TicketAuthority authority;
  authority.rootDER = util::toBytes(
      makeCertificate(name + "-root", "", ca, "3650", none, "ec:P-384"));
  authority.intermediateDER = util::toBytes(
      makeCertificate(name + "-ca", name + "-root",
                      ca + intermediateExtension, "3650", none, "ec:P-256"));
  authority.signerDER = util::toBytes(makeCertificate(
      name + "-signer", name + "-ca",
      "basicConstraints=critical,CA:FALSE\n"
      "keyUsage=critical,digitalSignature\n" +
          signerExtension,
      days, none, "ec:P-256"));
  authority.root = ut::tmpDir() + "/" + name + "-root.pem";
  authority.signerKey = ut::tmpDir() + "/" + name + "-signer.key";
  return authority;
}

util::Bytes makeTicketPayload(const std::vector<TicketEntry> &entries,
                              int64_t time) {
  util::Bytes payload = util::toBytes("g8tk");
  appendLE(payload, 2, 2);
  appendLE(payload, 20, 2);
  appendLE(payload, entries.size(), 4);
  appendLE(payload, 0, 4);
  appendLE(payload, static_cast<uint64_t>(time), 8);

  for (const TicketEntry &entry : entries) {
    payload.push_back(entry.first);
    payload.insert(payload.end(), entry.second.begin(),
                   entry.second.begin() + 20);
  }

  return payload;
}

util::Bytes signTicket(const TicketAuthority &authority,
                       const util::Bytes &payload) {
  const util::Bytes chain =
      der::sequence({authority.signerDER, authority.intermediateDER});
  util::Bytes ticket = util::toBytes("s8ch");
  appendLE(ticket, 1, 4);
  appendLE(ticket, chain.size(), 4);
  appendLE(ticket, payload.size(), 4);
  util::append(ticket, chain);
  util::append(ticket, payload);

  std::string pem, error;
  REQUIRE(ut::readFile(authority.signerKey, pem));
  x509::KeyFile contents;
  REQUIRE(x509::readKeyFile(util::toBytes(pem), "", contents, error) ==
          x509::PKCS12_OK);
  REQUIRE(contents.keys.size() == 1);
  const util::Bytes digest = crypto::hash(crypto::SHA256, ticket);
  util::Bytes raw;
  REQUIRE(crypto::getBackend().signECDSA(contents.keys.front().ec,
                                         crypto::SHA256, digest.data(),
                                         digest.size(), raw, error));
  const auto half = raw.begin() + static_cast<std::ptrdiff_t>(raw.size() / 2);
  util::append(ticket,
               der::sequence(
                   {der::unsignedInteger(util::Bytes(raw.begin(), half)),
                    der::unsignedInteger(util::Bytes(half, raw.end()))}));
  return ticket;
}

util::Bytes makeXarTrailer(const util::Bytes &ticket) {
  util::Bytes trailer;
  appendXarRecord(trailer, 1, util::Bytes());
  appendXarRecord(trailer, 2, ticket);
  return trailer;
}

} // namespace harness
