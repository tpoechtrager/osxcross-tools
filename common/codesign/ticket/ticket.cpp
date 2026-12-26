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

#include "common/codesign/ticket/ticket.h"

#include <algorithm>
#include <cstring>

#include "common/crypto/der/der.h"
#include "common/crypto/trust/chain.h"

namespace ticket {

namespace {

// The markers of "Software Ticket Signing" and of its issuer "Apple System
// Integration CA 4".
const char *const OIDTicketSigner = "1.2.840.113635.100.6.1.30";
const char *const OIDTicketCA = "1.2.840.113635.100.6.2.17";

constexpr size_t HeaderSize = 16;
constexpr size_t PayloadHeaderSize = 24;
constexpr size_t HashSize = 20;
constexpr size_t MaxPadding = 15;

bool fail(const std::string &message, std::string &error) {
  error = message;
  return false;
}

bool parseCertificates(const uint8_t *data, size_t size, Ticket &ticket,
                       std::string &error) {
  der::Reader reader(data, size);
  der::Element sequence;

  if (!reader.read(der::TagSequence, sequence) || !reader.atEnd())
    return fail("invalid certificates in the ticket", error);

  der::Reader content(sequence);

  while (!content.atEnd()) {
    der::Element element;
    x509::Certificate certificate;
    std::string reason;

    if (!content.next(element))
      return fail("invalid certificates in the ticket", error);

    if (!x509::parseCertificate(element.getEncoding(), certificate, reason))
      return fail("certificate of the ticket: " + reason, error);

    ticket.certificates.push_back(certificate);
  }

  if (ticket.certificates.empty())
    return fail("no certificate in the ticket", error);

  return true;
}

bool parsePayload(const uint8_t *data, size_t size, Ticket &ticket,
                  std::string &error) {
  if (size < PayloadHeaderSize || memcmp(data, "g8tk", 4) != 0)
    return fail("invalid payload of the ticket", error);

  if (util::readLE16(data + 4) != 2 || util::readLE16(data + 6) != HashSize)
    return fail("unknown version of the payload of the ticket", error);

  const uint32_t count = util::readLE32(data + 8);
  const size_t rest = size - PayloadHeaderSize;

  if (rest % (1 + HashSize) != 0 || count != rest / (1 + HashSize))
    return fail("invalid number of entries in the ticket", error);

  const uint64_t time = util::readLE64(data + 16);

  if (time > INT64_MAX)
    return fail("invalid time of the ticket", error);

  ticket.time = static_cast<int64_t>(time);
  ticket.entries.reserve(count);

  for (const uint8_t *p = data + PayloadHeaderSize; p != data + size;
       p += 1 + HashSize) {
    Entry entry;
    entry.algorithm = *p == 1   ? crypto::SHA1
                      : *p == 2 ? crypto::SHA256
                                : crypto::UNKNOWN_HASH_ALGORITHM;
    entry.hash.assign(p + 1, p + 1 + HashSize);
    ticket.entries.push_back(entry);
  }

  return true;
}

} // unnamed namespace

bool parse(const util::Bytes &data, Ticket &ticket, std::string &error) {
  ticket = Ticket();

  if (data.size() < HeaderSize || memcmp(data.data(), "s8ch", 4) != 0)
    return fail("not a ticket", error);

  if (util::readLE32(&data[4]) != 1)
    return fail("unknown version of the ticket", error);

  const uint64_t certificatesSize = util::readLE32(&data[8]);
  const uint64_t payloadSize = util::readLE32(&data[12]);
  const uint64_t signedSize = HeaderSize + certificatesSize + payloadSize;

  if (signedSize >= data.size())
    return fail("the ticket is cut off", error);

  const uint8_t *const certificates = data.data() + HeaderSize;

  if (!parseCertificates(certificates, static_cast<size_t>(certificatesSize),
                         ticket, error) ||
      !parsePayload(certificates + certificatesSize,
                    static_cast<size_t>(payloadSize), ticket, error))
    return false;

  const auto signature =
      data.begin() + static_cast<std::ptrdiff_t>(signedSize);
  der::Reader reader(data.data() + signedSize,
                     data.size() - static_cast<size_t>(signedSize));
  der::Element element;

  if (!reader.read(der::TagSequence, element))
    return fail("invalid signature of the ticket", error);

  const auto padding =
      signature + static_cast<std::ptrdiff_t>(element.encodedSize);

  if (data.end() - padding > static_cast<std::ptrdiff_t>(MaxPadding) ||
      std::any_of(padding, data.end(), [](uint8_t byte) { return byte != 0; }))
    return fail("data after the signature of the ticket", error);

  ticket.signedData.assign(data.begin(), signature);
  ticket.signature = element.getEncoding();
  return true;
}

bool verify(const Ticket &ticket, const std::vector<util::Bytes> &roots,
            std::string &error) {
  if (ticket.certificates.empty())
    return fail("no certificate in the ticket", error);

  const x509::Certificate &signer = ticket.certificates.front();

  if (signer.keyType != x509::EC_KEY)
    return fail("unknown kind of key of the signer of the ticket", error);

  util::Bytes signature;
  const util::Bytes digest = crypto::hash(crypto::SHA256, ticket.signedData);
  std::string reason;

  if (!x509::decodeECDSASignature(ticket.signature, signer.ecKey.curve,
                                  signature) ||
      !crypto::getBackend().verifyECDSA(signer.ecKey, crypto::SHA256,
                                        digest.data(), digest.size(),
                                        signature, reason))
    return fail("the signature of the ticket does not match", error);

  trust::Policy policy;
  policy.time = ticket.time;
  policy.signerExtensions.push_back(OIDTicketSigner);
  policy.intermediateExtensions.push_back(OIDTicketCA);
  std::vector<x509::Certificate> path;

  if (!trust::verifyChain(signer, ticket.certificates, roots, policy, path,
                          reason))
    return fail("the signer of the ticket is not trusted: " + reason, error);

  // The markers of the signer alone do not say who issued it.
  if (path.size() < 3)
    return fail("the signer of the ticket is not trusted: no intermediate "
                "certificate",
                error);

  return true;
}

bool contains(const Ticket &ticket, crypto::HashAlgorithm algorithm,
              const util::Bytes &digest) {
  if (digest.size() < HashSize)
    return false;

  return std::any_of(ticket.entries.begin(), ticket.entries.end(),
                     [&](const Entry &entry) {
                       return entry.algorithm == algorithm &&
                              std::equal(entry.hash.begin(), entry.hash.end(),
                                         digest.begin());
                     });
}

} // namespace ticket
