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

// Signing identities: signing with one (common/crypto/identity/lookup.h finds
// it), and checking the CMS signature of signed code.

#include <memory>
#include <string>
#include <vector>

#include "common/base/http/http.h"
#include "common/codesign/requirements/requirements.h"
#include "sign/options.h"
#include "common/codesign/signature/embedded.h"
#include "common/crypto/identity/lookup.h"
#include "common/crypto/x509/x509.h"

namespace identity {

// How codesign looks up the identity of -s: any certificate qualifies, and
// the password of a PKCS#12 file comes from OSXCROSS_CODESIGN_PASSWORD or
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
// as "The timestamp service is not available.".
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
  util::Bytes getDesignatedRequirement(
      const std::string &identifier) const override;
  bool sign(const std::vector<util::Bytes> &codeDirectories,
            const std::vector<uint8_t> &hashTypes, util::Bytes &cms,
            std::string &error) const override;

private:
  x509::Identity identity;
  int64_t signingTime;
  bool hasTimestampURL;
  http::URL timestampURL;
};

// The time to sign with: SOURCE_DATE_EPOCH if it is set, otherwise now.
int64_t getSigningTime();

// Checks the CMS signature of a signature that is not ad hoc: the
// signature over the first CodeDirectory, the CDHashes of all of them, the
// chain, and the team ID. For verify::Options::verifyCMS.
bool verifyCMS(const signature::EmbeddedSignature &embedded,
               std::string &error);

// The certificates of the CMS signature, the signer first, for
// requirements; empty for ad-hoc signatures.
std::vector<requirements::Certificate> getCertificates(
    const signature::EmbeddedSignature &embedded);

} // namespace identity

#endif // OSXCROSS_CODESIGN_IDENTITY_IDENTITY_H
