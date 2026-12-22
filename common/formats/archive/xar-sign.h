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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_SIGN_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_SIGN_H

// Signs a XAR archive (a .pkg) the way Apple's productsign does: it writes a
// new archive with a new table of contents (formatted like libxml2 writes it,
// zlib compressed, with the signing time as <creation-time>), the checksum
// of that table, an RSA signature of it and a detached CMS signature at the
// start of the heap, and the data of the members, copied unchanged, behind
// them. An existing signature is replaced. Measured with productsign of
// macOS 26 (see the layout in the tools' tests): the checksum is at offset 0
// (SHA-1, 20 bytes), the RSA signature at 20 (the size of the key's modulus),
// the CMS signature behind it in a slot of 6144 bytes, or 9216 with a
// time-stamp token, filled up with zeros.
//
// What is kept of the old table: every element but <creation-time>,
// <checksum>, <signature> and <x-signature>, in its order, with its
// attributes and text; the offsets of <data> and <ea> are rewritten. What is
// refused: a heap range that two members share or that overlaps another one,
// a range outside the archive, an element that refers to the heap and is not
// <data> or <ea>, a <data> or <ea> without <length>, and an element that has
// both children and text. Comments and processing instructions of the old
// table are dropped, as is data in the heap that no element refers to.

#include <string>

#include "common/crypto/cms/cms.h"
#include "common/crypto/x509/x509.h"
#include "common/formats/archive/source.h"
#include "common/formats/compress/sink.h"

namespace archive {

struct XarSignSettings {
  XarSignSettings() : identity(nullptr), signingTime(0), zlibLevel(9) {}

  // The signer: an RSA key and its chain, the leaf first. Its certificates
  // go into <KeyInfo> of both signatures in this order (the CMS signature
  // itself has them in DER order).
  const x509::Identity *identity;
  // Seconds since 1970; <creation-time> and the signing time of the CMS
  // signature.
  int64_t signingTime;
  // Gets the time-stamp token of the CMS signature value (see
  // cms::signPackage()); none if empty. It changes the size of the CMS slot.
  cms::Timestamper timestamper;
  // libdeflate's level for the table of contents.
  int zlibLevel;
};

// Writes the signed archive of 'input' to 'output'. Nothing is written
// before everything is signed and checked, so a failure of the signer, of
// the time-stamp or of the size of the CMS slot leaves 'output' alone; a
// failure of the source or of the sink during the copy of the members does
// not. 'error' says why it failed.
bool signXar(const Source &input, const XarSignSettings &settings,
             compress::Sink &output, std::string &error);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_SIGN_H
