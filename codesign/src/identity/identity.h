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

#ifndef OSXCROSS_CODESIGN_IDENTITY_IDENTITY_H
#define OSXCROSS_CODESIGN_IDENTITY_IDENTITY_H

// Signing with an identity, which common/crypto/identity/lookup.h finds.

#include <memory>
#include <string>
#include <vector>

#include "common/base/http/http.h"
#include "sign/options.h"
#include "common/crypto/identity/lookup.h"
#include "common/crypto/x509/x509.h"

namespace identity {

// How codesign looks up the identity of -s: the certificate must be for code
// signing, with a chain that verify::checkCMS() accepts, and the password of a
// PKCS#12 file comes from OSXCROSS_CODESIGN_PASSWORD or
// OSXCROSS_CODESIGN_PASSWORD_FILE.
LookupPolicy getLookupPolicy();

// The designated requirement that Apple's codesign gives code signed with
// this chain: with Apple's root, the one of the kind of certificate
// (development and distribution, Developer ID, or Apple's own);
// otherwise one that names a certificate of the chain by its hash.
std::string makeDesignatedRequirement(
    const std::string &identifier, const std::vector<x509::Certificate> &chain);

// The time-stamp authority of Apple's codesign for --timestamp without a
// URL.
extern const char *const DefaultTimestampURL;

// How long Apple's codesign waits for a time-stamp authority.
constexpr double TimestampTimeoutSeconds = 15;

// True for a chain that Apple's codesign time-stamps without --timestamp:
// one with a Developer ID Application certificate as the leaf, whatever
// its root.
bool isTimestampedByDefault(const std::vector<x509::Certificate> &chain);

// Asks the authority at 'url' for a time-stamp token of 'signature' and
// checks the token. The errors are the messages of Apple's codesign, such
// as "The timestamp service is not available.". With https, which is an
// extension, that one is followed by the reason.
bool getTimestampToken(const http::URL &url, const util::Bytes &signature,
                       double timeoutSeconds, util::Bytes &token,
                       std::string &error);

class CertificateSigner : public sign::Signer {
public:
  // 'signingTime' in seconds since 1970. 'timestampURL': the time-stamp
  // authority, nullptr for signatures without a time-stamp.
  CertificateSigner(const x509::Identity &identity, int64_t signingTime,
                    const http::URL *timestampURL = nullptr);

  std::string getTeamID() const override;
  bool getDesignatedRequirement(const std::string &identifier,
                                util::Bytes &set,
                                std::string &error) const override;
  bool sign(const std::vector<util::Bytes> &codeDirectories,
            const std::vector<uint8_t> &hashTypes, util::Bytes &cms,
            std::string &error) const override;

private:
  x509::Identity identity;
  int64_t signingTime;
  bool hasTimestampURL;
  http::URL timestampURL;
};

} // namespace identity

#endif // OSXCROSS_CODESIGN_IDENTITY_IDENTITY_H
