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

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "common/base/http/http.h"
#include "common/codesign/requirements/requirements.h"
#include "sign/options.h"
#include "common/codesign/signature/embedded.h"
#include "common/crypto/cms/cms.h"
#include "common/crypto/identity/lookup.h"
#include "common/crypto/x509/x509.h"
#include "common/codesign/verify/signature.h"

namespace identity {

// How codesign looks up the identity of -s: the certificate must be for code
// signing, with a chain that checkCMS() accepts, and the password of a PKCS#12
// file comes from OSXCROSS_CODESIGN_PASSWORD or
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

// Whether a root certificate (DER) is Apple's. Tests take one of their own.
typedef std::function<bool(const util::Bytes &)> RootPredicate;

// Whether the authority with 'timestampChain' may have made the time-stamp of
// code signed with 'chain'; both end with the root. Under Apple's root it
// must be Apple's: the token is not signed by the signer, so anybody could
// replace it by one of another authority with another time.
bool isAcceptedAuthority(
    const std::vector<x509::Certificate> &chain,
    const std::vector<x509::Certificate> &timestampChain,
    const RootPredicate &isAppleRoot = requirements::isAppleRoot);

// Checks the CMS signature of a signature that is not ad hoc: the
// signature over the first CodeDirectory, the CDHashes of all of them, the
// certificate chain, and the team ID. The chain must be valid for code
// signing and end at a self-issued certificate of the CMS signature, which
// need not be trusted; that is what requirements are for. On success,
// 'data.chain' is the accepted chain. Returns verify::VALID, INVALID,
// UNTRUSTED or EXPIRED, with the reason in 'error'. 'isAppleRoot' is the
// one of isAcceptedAuthority().
verify::Status checkCMS(
    const signature::EmbeddedSignature &embedded, cms::SignedData &data,
    std::string &error,
    const RootPredicate &isAppleRoot = requirements::isAppleRoot);

// checkCMS() for verify::Options::verifyCMS; 'certificates' is the accepted
// chain, the signer first.
verify::Status verifyCMS(const signature::EmbeddedSignature &embedded,
                         std::vector<requirements::Certificate> &certificates,
                         std::string &error);

} // namespace identity

#endif // OSXCROSS_CODESIGN_IDENTITY_IDENTITY_H
