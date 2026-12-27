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

#include "common/crypto/identity/purpose.h"

#include "test-framework/test.h"

namespace {

x509::Certificate makeLeaf(const char *marker) {
  x509::Certificate leaf;

  if (marker)
    leaf.extensions.insert(std::string("1.2.840.113635.100.6.1.") + marker);

  return leaf;
}

} // unnamed namespace

TEST("the purposes of certificates") {
  CHECK(identity::hasPurpose(makeLeaf("2"), identity::DEVELOPMENT, false));
  CHECK(!identity::hasPurpose(makeLeaf("2"), identity::DEVELOPMENT, true));
  CHECK(!identity::hasPurpose(makeLeaf("2"), identity::DISTRIBUTION, false));
  CHECK(identity::hasPurpose(makeLeaf("12"), identity::DEVELOPMENT, true));
  CHECK(identity::hasPurpose(makeLeaf("4"), identity::DISTRIBUTION, false));
  CHECK(identity::hasPurpose(makeLeaf("7"), identity::DISTRIBUTION, true));
  CHECK(!identity::hasPurpose(makeLeaf("13"), identity::DISTRIBUTION, true));
  CHECK(identity::hasPurpose(makeLeaf("13"), identity::DEVELOPER_ID, true));
  CHECK(identity::hasPurpose(makeLeaf(nullptr), identity::DEVELOPER_ID, true));

  x509::Certificate leaf;
  CHECK(!identity::isCodeSigningCertificate(leaf));
  leaf.extendedKeyUsages.insert("1.3.6.1.5.5.7.3.3");
  CHECK(!identity::isCodeSigningCertificate(leaf));
  leaf.keyUsage = x509::KeyUsageDigitalSignature;
  CHECK(identity::isCodeSigningCertificate(leaf));
}
