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

#include "common/formats/archive/timestamp-roots.h"

#include "common/base/util/text.h"
#include "common/crypto/crypto.h"
#include "common/crypto/x509/x509.h"
#include "test-framework/test.h"

TEST("the roots of the other time-stamp services are the recorded ones") {
  const char *const expected[] = {
      "552f7bdcf1a7af9e6ce672017f4f12abf77240c78e761ac203d1d9d20ac89988",
      "e793c9b02fd8aa13e21c31228accb08119643b749c898964b1746d46c3d4cbd2"};
  const std::vector<archive::XarTimestampService> services =
      archive::getOtherTimestampServices();
  REQUIRE(services.size() == 2u);

  for (size_t i = 0; i < services.size(); ++i) {
    REQUIRE(services[i].anchors.size() == 1u);
    CHECK_EQ(util::toHex(crypto::hash(crypto::SHA256,
                                      services[i].anchors[0])),
             expected[i]);
    x509::Certificate root;
    std::string error;
    REQUIRE(x509::parseCertificate(services[i].anchors[0], root, error));
    CHECK(root.issuer == root.subjectName && root.isCA);
  }
}
