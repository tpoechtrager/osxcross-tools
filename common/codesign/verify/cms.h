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

#ifndef OSXCROSS_COMMON_CODESIGN_VERIFY_CMS_H
#define OSXCROSS_COMMON_CODESIGN_VERIFY_CMS_H

// Checking the CMS signature of signed code and the certificates in it.

#include <functional>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/codesign/requirements/requirements.h"
#include "common/codesign/signature/embedded.h"
#include "common/codesign/verify/signature.h"
#include "common/crypto/cms/cms.h"
#include "common/crypto/trust/chain.h"
#include "common/crypto/x509/x509.h"

namespace verify {

// What Apple's codesign on macOS 26 asks of the chain of a signer.
trust::Policy getChainPolicy();

// A chain of a development, distribution or Developer ID certificate of
// Apple, by the requirement of Apple's SecStaticCode::isAppleDeveloperCert.
bool isAppleDeveloperChain(const std::vector<x509::Certificate> &chain);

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

// What requirements are evaluated against.
std::vector<requirements::Certificate> convertChain(
    const std::vector<x509::Certificate> &chain);

// Checks the CMS signature of a signature that is not ad hoc: the
// signature over the first CodeDirectory, the CDHashes of all of them, the
// certificate chain, and the team ID. The chain must be valid for code
// signing and end at a self-issued certificate of the CMS signature, which
// need not be trusted; that is what requirements are for. On success,
// 'data.chain' is the accepted chain. Returns VALID, INVALID, UNTRUSTED or
// EXPIRED, with the reason in 'error'. 'isAppleRoot' is the one of
// isAcceptedAuthority().
Status checkCMS(const signature::EmbeddedSignature &embedded,
                cms::SignedData &data, std::string &error,
                const RootPredicate &isAppleRoot = requirements::isAppleRoot);

// checkCMS() for Options::verifyCMS; 'certificates' is the accepted
// chain, the signer first.
Status verifyCMS(const signature::EmbeddedSignature &embedded,
                 std::vector<requirements::Certificate> &certificates,
                 std::string &error);

} // namespace verify

#endif // OSXCROSS_COMMON_CODESIGN_VERIFY_CMS_H
