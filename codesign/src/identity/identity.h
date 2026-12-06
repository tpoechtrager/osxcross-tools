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

// Signing identities: signing with one (keychain.h finds it), and checking
// the CMS signature of signed code.

#include <memory>
#include <string>
#include <vector>

#include "requirements/requirements.h"
#include "sign/options.h"
#include "signature/embedded.h"
#include "x509/x509.h"

namespace identity {

// The designated requirement that Apple's codesign gives code signed with
// this chain: with Apple's root, the one of the kind of certificate
// (development and distribution, Developer ID, or Apple's own);
// otherwise one that names a certificate of the chain by its hash.
std::string makeDesignatedRequirement(
    const std::string &identifier, const std::vector<x509::Certificate> &chain);

class CertificateSigner : public sign::Signer {
public:
  // 'signingTime' in seconds since 1970.
  CertificateSigner(const x509::Identity &identity, int64_t signingTime);

  std::string getTeamID() const override;
  util::Bytes getDesignatedRequirement(
      const std::string &identifier) const override;
  bool sign(const std::vector<util::Bytes> &codeDirectories,
            const std::vector<uint8_t> &hashTypes, util::Bytes &cms,
            std::string &error) const override;

private:
  x509::Identity identity;
  int64_t signingTime;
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
