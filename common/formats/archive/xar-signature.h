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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_SIGNATURE_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_SIGNATURE_H

// Apple's signatures of XAR archives (.xip, .pkg). xar signs the digest of
// the compressed table of contents that the heap holds (SHA-1 in every
// archive of Apple that was examined, see XarReader::tocDigest()):
//
//   - <signature style="RSA">: RSA PKCS#1 v1.5 over that digest, with the
//     certificates in <KeyInfo>, the signer first;
//   - <x-signature style="CMS">: detached CMS SignedData over the same
//     digest bytes, in packages besides the RSA signature.
//
// The table holds the checksum of each member's archived bytes, so the
// signature covers the data only together with those checksums
// (verifyXarMembers()).
//
// Policy: the archive must have exactly one RSA signature, and it must
// verify and chain to an anchor for the purpose of the policy. A CMS
// signature, if there is one, must verify the same way (cms::verify(),
// including its time-stamp token) with a signer that passes the same
// chain check. Other styles fail.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/crypto/trust/chain.h"
#include "common/formats/archive/xar.h"

namespace archive {

enum XarSignatureStatus {
  XAR_SIGNATURE_VALID,
  XAR_SIGNATURE_MISSING,     // no RSA signature, or no table digest
  XAR_SIGNATURE_UNSUPPORTED, // an unknown style or digest
  XAR_SIGNATURE_INVALID,     // malformed, or the signature does not match
  XAR_SIGNATURE_UNTRUSTED    // the signer does not chain to an anchor
};

struct XarTrust {
  std::vector<util::Bytes> anchors;
  trust::Policy policy;
};

// The built-in Apple roots (apple-roots.h) with the policy of Apple's
// software update signer: extended key usage 1.2.840.113635.100.4.1, the
// signer extension 1.2.840.113635.100.6.1.29.2 and the intermediate
// extension 1.2.840.113635.100.6.2.19, checked at 'time' (seconds since
// 1970). No revocation check.
XarTrust getAppleSoftwareUpdateTrust(int64_t time);

struct XarSignatureResult {
  XarSignatureResult() : checkedCms(false) {}

  std::string signer; // the common name of the RSA signer
  bool checkedCms;    // the archive had a CMS signature, and it passed
};

// Checks the signatures of an opened archive as described above.
XarSignatureStatus verifyXarSignature(const XarReader &reader,
                                      const XarTrust &trust,
                                      XarSignatureResult &result,
                                      std::string &error);

// Reads the archived bytes of every member with data and compares them with
// the <archived-checksum> of the table (sha1 or sha256). Fails for a member
// without such a checksum and for a mismatch. The bytes are read once more
// when the member is used; a file that changes between the two reads is not
// detected.
bool verifyXarMembers(const XarReader &reader, std::string &error);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_SIGNATURE_H
