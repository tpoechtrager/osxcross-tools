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

// What only the OpenSSL backend does: PKCS#12 files.

#include "crypto/crypto.h"

#include "framework/files.h"
#include "framework/test.h"
#include "harness/openssl.h"
#include "util/bytes.h"

namespace {

const crypto::Backend &requireOpenSSLBackend() {
  const crypto::Backend *backend = crypto::findBackend("openssl");

  if (!backend)
    SKIP("the OpenSSL backend is not compiled in");

  return *backend;
}

std::string readDER(const std::vector<std::string> &args) {
  const std::string out = ut::tmpDir() + "/out.der";
  std::vector<std::string> command = args;
  command.push_back("-outform");
  command.push_back("DER");
  command.push_back("-out");
  command.push_back(out);
  harness::runOpenSSL(command);
  std::string der;
  REQUIRE(ut::readFile(out, der));
  return der;
}

// Writes key.pem, cert.pem and the PKCS#12 file test.p12 with the password
// "secret" and the extra options of openssl pkcs12 -export.
void writePKCS12(const std::string &keyType,
                 const std::vector<std::string> &options) {
  harness::generateKey(keyType, "key.pem");
  harness::runOpenSSL({"req", "-x509", "-new", "-key", "key.pem", "-out",
                       "cert.pem", "-subj", "/CN=Test", "-days", "1"});
  std::vector<std::string> command = {
      "pkcs12", "-export",   "-inkey",          "key.pem", "-in",
      "cert.pem", "-out",    "test.p12",        "-passout", "pass:secret"};
  command.insert(command.end(), options.begin(), options.end());
  harness::runOpenSSL(command);
}

} // unnamed namespace

TEST("PKCS#12 files give the key as PKCS#8 and the certificate") {
  const crypto::Backend &backend = requireOpenSSLBackend();
  const std::vector<std::vector<std::string>> variants = {
      {}, {"-legacy"}, {"-keypbe", "AES-256-CBC", "-certpbe", "AES-256-CBC"}};

  for (const char *keyType : {"rsa:2048", "ec:P-256"}) {
    for (const std::vector<std::string> &options : variants) {
      ut::Context context(std::string(keyType) +
                          (options.empty() ? "" : " " + options.front()));
      writePKCS12(keyType, options);

      std::string file;
      REQUIRE(ut::readFile(ut::tmpDir() + "/test.p12", file));
      crypto::PKCS12Contents contents;
      std::string error;
      REQUIRE(backend.decodePKCS12(util::toBytes(file), "secret", contents,
                                   error));
      CHECK_EQ(util::toString(contents.privateKeyInfo),
               readDER({"pkey", "-in", "key.pem"}));
      REQUIRE(contents.certificates.size() == 1);
      CHECK_EQ(util::toString(contents.certificates[0]),
               readDER({"x509", "-in", "cert.pem"}));

      CHECK(!backend.decodePKCS12(util::toBytes(file), "wrong", contents,
                                  error));
      CHECK_CONTAINS(error, "cannot decrypt the PKCS#12 file");
    }
  }
}

TEST("a PKCS#12 file with an empty password") {
  const crypto::Backend &backend = requireOpenSSLBackend();
  harness::generateKey("rsa:2048", "key.pem");
  harness::runOpenSSL({"req", "-x509", "-new", "-key", "key.pem", "-out",
                       "cert.pem", "-subj", "/CN=Test", "-days", "1"});
  harness::runOpenSSL({"pkcs12", "-export", "-inkey", "key.pem", "-in",
                       "cert.pem", "-out", "test.p12", "-passout", "pass:"});

  std::string file;
  REQUIRE(ut::readFile(ut::tmpDir() + "/test.p12", file));
  crypto::PKCS12Contents contents;
  std::string error;
  REQUIRE(backend.decodePKCS12(util::toBytes(file), "", contents, error));
  CHECK(!contents.privateKeyInfo.empty());
}

TEST("a file that is not PKCS#12 is an error") {
  const crypto::Backend &backend = requireOpenSSLBackend();
  crypto::PKCS12Contents contents;
  std::string error;
  CHECK(!backend.decodePKCS12(util::toBytes("not a PKCS#12 file"), "",
                              contents, error));
  CHECK_CONTAINS(error, "cannot read the PKCS#12 file");
}
