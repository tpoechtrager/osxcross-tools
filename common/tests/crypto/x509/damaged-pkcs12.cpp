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

// Random changes to PKCS#12 files: the reader gives errors, never crashes.
// The random numbers have fixed seeds, so a failure can be repeated.

#include "common/crypto/x509/x509.h"

#include <random>
#include <string>

#include "common/base/util/bytes.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/mutate.h"
#include "common/tests/harness/openssl.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("damaged PKCS#12 files") {
  // Without MAC, every change reaches the decryption and the bags.
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  const std::string path = ut::tmpDir() + "/nomac.p12";
  harness::runOpenSSL({"pkcs12", "-export", "-inkey", pki.leafKey, "-in",
                       pki.leafPEM, "-certfile", pki.intermediatePEM,
                       "-nomac", "-legacy", "-out", path, "-passout",
                       "pass:secret"});
  std::string withoutMAC, withMAC;
  REQUIRE(ut::readFile(path, withoutMAC));
  REQUIRE(ut::readFile(pki.identityP12, withMAC));
  std::mt19937 random(4);

  for (int i = 0; i < 300; ++i) {
    for (const std::string &original : {withoutMAC, withMAC}) {
      x509::KeyFile contents;
      std::string error;
      x509::readKeyFile(
          harness::mutateBytes(util::toBytes(original), random), "secret",
          contents, error);
    }
  }
}
