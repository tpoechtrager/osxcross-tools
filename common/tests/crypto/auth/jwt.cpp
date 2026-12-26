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

#include "common/crypto/auth/jwt.h"

#include "common/base/json/json.h"
#include "common/base/util/bytes.h"
#include "common/crypto/x509/x509.h"
#include "common/tests/harness/openssl.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

crypto::ECPrivateKey readKey(const std::string &path) {
  std::string text, error;
  REQUIRE(ut::readFile(path, text));
  std::vector<std::pair<std::string, util::Bytes>> blocks;
  REQUIRE(x509::parsePEM(text, blocks, error));
  x509::PrivateKey key;
  REQUIRE(blocks.size() == 1 &&
          x509::parsePrivateKey(blocks[0].second, key, error));
  return key.ec;
}

// Splits a token, writes the DER form of its signature for openssl, and prints
// the header and the claims.
const char *const Split = R"(
import base64, sys

def decode(text):
    assert "=" not in text
    return base64.b64decode(text + "=" * (-len(text) % 4), b"-_",
                            validate=True)

def integer(data):
    data = data.lstrip(b"\0") or b"\0"
    if data[0] & 0x80:
        data = b"\0" + data
    return b"\x02" + bytes([len(data)]) + data

parts = sys.argv[1].split(".")
assert len(parts) == 3
signature = decode(parts[2])
assert len(signature) == 64
body = integer(signature[:32]) + integer(signature[32:])
open("jwt.sig", "wb").write(b"\x30" + bytes([len(body)]) + body)
open("jwt.txt", "w").write(parts[0] + "." + parts[1])
print(decode(parts[0]).decode())
print(decode(parts[1]).decode())
)";

} // unnamed namespace

TEST("a token that openssl accepts") {
  const std::string path = harness::generateKey("ec:P-256", "key.pem");
  const crypto::ECPrivateKey key = readKey(path);
  harness::runOpenSSL({"pkey", "-in", path, "-pubout", "-out", "pub.pem"});

  // The lengths of the claims give all three lengths of the last group.
  for (const char *audience : {"service", "service1", "service?>~"}) {
    ut::Context context(audience);
    plist::Value claims = plist::makeDict();
    claims.set("iss", plist::makeString("57246542-96fe-1a63"));
    claims.set("iat", plist::makeInteger(1528407600));
    claims.set("aud", plist::makeString(audience));
    std::string token, error;
    REQUIRE(auth::makeJWT(key, "2X9R4HXF34", claims, token, error));
    CHECK_EQ(harness::runPython(Split, {token}).out,
             "{\"alg\":\"ES256\",\"kid\":\"2X9R4HXF34\",\"typ\":\"JWT\"}\n"
             "{\"iss\":\"57246542-96fe-1a63\",\"iat\":1528407600,\"aud\":\"" +
                 std::string(audience) + "\"}\n");
    CHECK_EQ(harness::runOpenSSL({"dgst", "-sha256", "-verify", "pub.pem",
                                  "-signature", "jwt.sig", "jwt.txt"})
                 .out,
             "Verified OK\n");
  }
}

TEST("ES256 is only for P-256") {
  const crypto::ECPrivateKey key =
      readKey(harness::generateKey("ec:P-384", "key.pem"));
  std::string token, error;
  CHECK(!auth::makeJWT(key, "a", plist::makeDict(), token, error));
  CHECK_EQ(error, "ES256 needs a key of the curve P-256");
  CHECK_EQ(token, "");
}
