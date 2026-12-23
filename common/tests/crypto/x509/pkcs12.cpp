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

// PKCS#12 files written by the openssl tool in the schemes of OpenSSL 3
// and macOS, read with every crypto backend.

#include "common/crypto/x509/pkcs12.h"

#include <string>
#include <vector>

#include "common/crypto/crypto.h"
#include "common/crypto/der/der.h"
#include "common/tests/harness/openssl.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"
#include "common/crypto/x509/x509.h"

namespace {

// readPKCS12() uses the backend of OSXCROSS_TOOLS_CRYPTO. Returns true
// in a process started for one backend; otherwise starts one for each
// backend and returns false.
bool runForEachBackend() {
  if (ut::isSubRun())
    return true;

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    const ut::RunResult result = ut::runThisTestInNewProcess(
        {std::string("OSXCROSS_TOOLS_CRYPTO=") + backend->getName()});
    CHECK_EQ(result.exitCode, 0);

    if (result.exitCode != 0)
      CHECK_EQ(result.out + result.err, "");
  }

  return false;
}

std::string readDER(const std::vector<std::string> &args) {
  const std::string out = ut::tmpDir() + "/out.der";
  std::vector<std::string> command = args;
  command.insert(command.end(), {"-outform", "DER", "-out", out});
  harness::runOpenSSL(command);
  std::string der;
  REQUIRE(ut::readFile(out, der));
  return der;
}

// The key as PKCS#8, as PKCS#12 stores it. "openssl pkey" of some versions
// (3.5.6 on FreeBSD) writes RSA keys as PKCS#1 here.
std::string readKey(const std::string &file) {
  return readDER({"pkcs8", "-topk8", "-nocrypt", "-in", file});
}

// Writes <name>.key and <name>.pem, a self-signed certificate.
void writeKeyAndCertificate(const std::string &keyType,
                            const std::string &name) {
  harness::generateKey(keyType, name + ".key");
  harness::runOpenSSL({"req", "-x509", "-new", "-key", name + ".key", "-out",
                       name + ".pem", "-subj", "/CN=" + name, "-days", "1"});
}

util::Bytes writePKCS12(const std::string &password,
                        const std::vector<std::string> &options) {
  std::vector<std::string> command = {
      "pkcs12", "-export", "-inkey", "test.key",      "-in",
      "test.pem", "-out",  "test.p12", "-passout", "pass:" + password};
  command.insert(command.end(), options.begin(), options.end());
  harness::runOpenSSL(command);
  std::string file;
  REQUIRE(ut::readFile(ut::tmpDir() + "/test.p12", file));
  return util::toBytes(file);
}

// The schemes, as options of openssl pkcs12 -export.
const std::vector<std::vector<std::string>> &getVariants() {
  static const std::vector<std::vector<std::string>> Variants = {
      // OpenSSL 3: PBES2 with AES-256 and a SHA-256 MAC.
      {},
      // OpenSSL 1.1: RC2-40 and 3DES with a SHA-1 MAC.
      {"-legacy"},
      // macOS 26 (security export -f pkcs12): the same with one MAC
      // iteration.
      {"-legacy", "-nomaciter"},
      {"-legacy", "-certpbe", "PBE-SHA1-RC2-128", "-keypbe",
       "PBE-SHA1-2DES"},
      {"-certpbe", "AES-128-CBC", "-keypbe", "DES-EDE3-CBC", "-macalg",
       "SHA384", "-iter", "1"},
      {"-certpbe", "AES-192-CBC", "-keypbe", "AES-192-CBC", "-macalg",
       "SHA1"},
      {"-nomac"},
      {"-keypbe", "NONE", "-certpbe", "NONE"},
  };
  return Variants;
}

} // unnamed namespace

TEST("the key and the certificate of each scheme") {
  harness::requireOpenSSL3();
  if (!runForEachBackend())
    return;

  harness::requireOpenSSL();

  for (const char *keyType : {"rsa:2048", "ec:P-256"}) {
    writeKeyAndCertificate(keyType, "test");
    const std::string key = readKey("test.key");
    const std::string certificate = readDER({"x509", "-in", "test.pem"});

    for (const std::vector<std::string> &options : getVariants()) {
      std::string name = keyType;

      for (const std::string &option : options)
        name += " " + option;

      ut::Context context(name);
      const util::Bytes file = writePKCS12("secret", options);
      std::vector<util::Bytes> keys, certificates;
      std::string error;
      REQUIRE(x509::readPKCS12(file, "secret", keys, certificates, error) ==
              x509::PKCS12_OK);
      REQUIRE(keys.size() == 1);
      CHECK_EQ(util::toString(keys[0]), key);
      REQUIRE(certificates.size() == 1);
      CHECK_EQ(util::toString(certificates[0]), certificate);
    }
  }
}

TEST("a wrong password") {
  if (!runForEachBackend())
    return;

  harness::requireOpenSSL3();
  writeKeyAndCertificate("ec:P-256", "test");

  for (const std::vector<std::string> &options : getVariants()) {
    // Without encryption, only the MAC needs the password.
    if (options.size() == 4 && options[1] == "NONE")
      continue;

    ut::Context context(options.empty() ? "default" : options.front());
    const util::Bytes file = writePKCS12("secret", options);
    std::vector<util::Bytes> keys, certificates;
    std::string error;
    CHECK(x509::readPKCS12(file, "Secret", keys, certificates, error) ==
          x509::PKCS12_WRONG_PASSWORD);
    CHECK_CONTAINS(error, "wrong password?");
    CHECK(x509::readPKCS12(file, "", keys, certificates, error) ==
          x509::PKCS12_WRONG_PASSWORD);
  }
}

TEST("empty and non-ASCII passwords") {
  if (!runForEachBackend())
    return;

  harness::requireOpenSSL3();
  writeKeyAndCertificate("ec:P-256", "test");

  // The PKCS#12 schemes encode the password as a BMPString, PBES2 and
  // PBMAC1 as UTF-8. Characters outside the BMP take two UTF-16 units.
  const std::string nonASCII = "p\xc3\xa4ss\xe2\x82\xac\xf0\x9f\x94\x91";

  for (const std::string &password : {std::string(), nonASCII}) {
    for (const std::vector<std::string> &options :
         {std::vector<std::string>(), std::vector<std::string>{"-legacy"},
          std::vector<std::string>{"-nomac"},
          std::vector<std::string>{"-legacy", "-nomac"}}) {
      ut::Context context(password + (options.empty() ? "" : " " +
                                                                  options[0]));
      const util::Bytes file = writePKCS12(password, options);
      std::vector<util::Bytes> keys, certificates;
      std::string error;
      CHECK(x509::readPKCS12(file, password, keys, certificates, error) ==
            x509::PKCS12_OK);
      CHECK_EQ(error, "");
      CHECK_EQ(keys.size(), 1u);
    }
  }
}

TEST("PBMAC1") {
  if (!runForEachBackend())
    return;

  const std::string openssl = harness::requireOpenSSL();
  writeKeyAndCertificate("rsa:2048", "test");
  const ut::RunResult result = ut::runProcess(
      {openssl, "pkcs12", "-export", "-inkey", "test.key", "-in", "test.pem",
       "-out", "test.p12", "-passout", "pass:secret", "-pbmac1_pbkdf2"},
      {"PATH=/usr/bin:/bin"}, std::string(), ut::tmpDir());

  if (result.exitCode != 0)
    SKIP("openssl cannot write PBMAC1 (OpenSSL 3.4 or later)");

  std::string file;
  REQUIRE(ut::readFile(ut::tmpDir() + "/test.p12", file));
  std::vector<util::Bytes> keys, certificates;
  std::string error;
  CHECK(x509::readPKCS12(util::toBytes(file), "secret", keys, certificates,
                         error) == x509::PKCS12_OK);
  CHECK_EQ(error, "");
  CHECK(x509::readPKCS12(util::toBytes(file), "wrong", keys, certificates,
                         error) == x509::PKCS12_WRONG_PASSWORD);
}

TEST("constructed OCTET STRINGs that are nested too deeply") {
  // A PKCS#12 file without MAC with one part, an empty SafeContents, in
  // 'levels' constructed OCTET STRINGs. They are inside the OCTET STRING
  // of the AuthenticatedSafe, where the limit of der::convertBER() does not
  // reach.
  const auto wrap = [](size_t levels) {
    // The headers, built from the inside out.
    std::vector<util::Bytes> headers;
    const util::Bytes primitive = der::octetString(der::sequence({}));
    size_t size = primitive.size();

    for (size_t i = 0; i < levels; ++i) {
      util::Bytes header = {0x24};

      if (size < 128) {
        header.push_back(static_cast<uint8_t>(size));
      } else {
        const int count = size < 0x100 ? 1 : size < 0x10000 ? 2 : 3;
        header.push_back(static_cast<uint8_t>(0x80 | count));

        for (int shift = (count - 1) * 8; shift >= 0; shift -= 8)
          header.push_back(static_cast<uint8_t>(size >> shift));
      }

      size += header.size();
      headers.push_back(header);
    }

    util::Bytes content;

    for (size_t i = headers.size(); i-- > 0;)
      util::append(content, headers[i]);

    util::append(content, primitive);
    const std::string data = "1.2.840.113549.1.7.1";
    const util::Bytes safe = der::sequence({der::sequence(
        {der::oid(data), der::encode(der::contextTag(0, true), content)})});
    return der::sequence(
        {der::integer(3),
         der::sequence({der::oid(data),
                        der::encode(der::contextTag(0, true),
                                    der::octetString(safe))})});
  };
  std::vector<util::Bytes> keys, certificates;
  std::string error;

  for (size_t levels : {0, 1, 8}) {
    ut::Context context(std::to_string(levels));
    CHECK(x509::readPKCS12(wrap(levels), "", keys, certificates, error) ==
          x509::PKCS12_OK);
  }

  for (size_t levels : {9, 100, 100000}) {
    ut::Context context(std::to_string(levels));
    CHECK(x509::readPKCS12(wrap(levels), "", keys, certificates, error) ==
          x509::PKCS12_INVALID);
  }
}

TEST("too many iterations in the parts of a file together") {
  harness::requireOpenSSL3();
  writeKeyAndCertificate("ec:P-256", "test");
  // 10,000,000 iterations each for the MAC and the key. With an empty
  // password the MAC is derived for both of its encodings, which uses up
  // the budget before the key.
  const util::Bytes file =
      writePKCS12("", {"-certpbe", "NONE", "-iter", "10000000"});
  std::vector<util::Bytes> keys, certificates;
  std::string error;
  CHECK(x509::readPKCS12(file, "", keys, certificates, error) ==
        x509::PKCS12_INVALID);
  CHECK_CONTAINS(error, "too many iterations");
}

TEST("broken files") {
  harness::requireOpenSSL();
  writeKeyAndCertificate("rsa:2048", "test");
  const util::Bytes file = writePKCS12("secret", {});
  std::vector<util::Bytes> keys, certificates;
  std::string error;

  for (size_t size : {size_t(0), size_t(1), file.size() / 2,
                      file.size() - 1}) {
    ut::Context context(std::to_string(size));
    CHECK(x509::readPKCS12(util::Bytes(file.begin(),
                                       file.begin() +
                                           static_cast<ptrdiff_t>(size)),
                           "secret", keys, certificates,
                           error) == x509::PKCS12_INVALID);
    CHECK_EQ(error, "not a PKCS#12 file");
  }

  CHECK(x509::readPKCS12(util::toBytes("junk"), "", keys, certificates,
                         error) == x509::PKCS12_INVALID);

  // A changed byte inside the protected contents fails the MAC, as with
  // Apple's "MAC verification failed during PKCS12 import (wrong
  // password?)".
  util::Bytes changed = file;
  changed[file.size() / 2] ^= 1;
  CHECK(x509::readPKCS12(changed, "secret", keys, certificates, error) ==
        x509::PKCS12_WRONG_PASSWORD);
  CHECK(keys.empty());
}

TEST("several identities, nested bags and unencrypted keys") {
  // openssl writes one key per file, so the file is put together here:
  // two key bags, one of them in a nested SafeContents bag, and three
  // certificates, without encryption and MAC.
  harness::requireOpenSSL();
  writeKeyAndCertificate("rsa:2048", "one");
  writeKeyAndCertificate("ec:P-256", "two");
  writeKeyAndCertificate("ec:P-256", "other");
  const std::string keyOne = readKey("one.key");
  const std::string keyTwo = readKey("two.key");

  auto bag = [](const char *oid, const util::Bytes &value) {
    return der::sequence(
        {der::oid(oid), der::encode(der::contextTag(0, true), {value})});
  };
  auto certBag = [&](const std::string &name) {
    return bag("1.2.840.113549.1.12.10.1.3",
               der::sequence(
                   {der::oid("1.2.840.113549.1.9.22.1"),
                    der::encode(der::contextTag(0, true),
                                {der::octetString(util::toBytes(readDER(
                                    {"x509", "-in", name + ".pem"})))})}));
  };
  const char *const keyBag = "1.2.840.113549.1.12.10.1.1";
  const util::Bytes nested = der::sequence(
      {bag(keyBag, util::toBytes(keyTwo)), certBag("two")});
  const util::Bytes safeContents = der::sequence(
      {bag(keyBag, util::toBytes(keyOne)), certBag("one"),
       bag("1.2.840.113549.1.12.10.1.6", nested), certBag("other")});
  auto data = [](const util::Bytes &content) {
    return der::sequence({der::oid("1.2.840.113549.1.7.1"),
                          der::encode(der::contextTag(0, true),
                                      {der::octetString(content)})});
  };
  const util::Bytes file = der::sequence(
      {der::integer(3), data(der::sequence({data(safeContents)}))});

  std::vector<util::Bytes> keys, certificates;
  std::string error;
  REQUIRE(x509::readPKCS12(file, "", keys, certificates, error) ==
          x509::PKCS12_OK);
  REQUIRE(keys.size() == 2);
  CHECK_EQ(util::toString(keys[0]), keyOne);
  CHECK_EQ(util::toString(keys[1]), keyTwo);
  CHECK_EQ(certificates.size(), 3u);

  x509::KeyFile contents;
  REQUIRE(x509::readKeyFile(file, "", contents, error) == x509::PKCS12_OK);
  const std::vector<x509::Identity> identities =
      x509::buildIdentities(contents);
  REQUIRE(identities.size() == 2);
  CHECK_EQ(identities[0].chain.front().commonName, "one");
  CHECK_EQ(identities[1].chain.front().commonName, "two");
}
