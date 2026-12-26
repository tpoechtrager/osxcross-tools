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

#include "common/tests/harness/certificates.h"

#include "common/tests/harness/openssl.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace harness {

const char *const AppleRootCA =
    "MIIEuzCCA6OgAwIBAgIBAjANBgkqhkiG9w0BAQUFADBiMQswCQYDVQQGEwJVUzETMBEG"
    "A1UEChMKQXBwbGUgSW5jLjEmMCQGA1UECxMdQXBwbGUgQ2VydGlmaWNhdGlvbiBBdXRo"
    "b3JpdHkxFjAUBgNVBAMTDUFwcGxlIFJvb3QgQ0EwHhcNMDYwNDI1MjE0MDM2WhcNMzUw"
    "MjA5MjE0MDM2WjBiMQswCQYDVQQGEwJVUzETMBEGA1UEChMKQXBwbGUgSW5jLjEmMCQG"
    "A1UECxMdQXBwbGUgQ2VydGlmaWNhdGlvbiBBdXRob3JpdHkxFjAUBgNVBAMTDUFwcGxl"
    "IFJvb3QgQ0EwggEiMA0GCSqGSIb3DQEBAQUAA4IBDwAwggEKAoIBAQDkkakJH5HbHkdQ"
    "6wXtXnmELes2oldMVeyLGYne+Uts9QerIjAC6Bg++FAJ039BqJj50cpmnCRrEdCju+Qb"
    "KsMflZ56DKRHi1vUFjczy8QPTc4UadHJGXL1XQ7Vf1+b8iUDulWPTV0N8WQ1IxVLFVkd"
    "s5T39pyez1C6wVhQZ48ItCD3y6wsIG9wtj8BMIy3Q88PnT3zK0koGsj+zrW5DtleHNbL"
    "PbU6rfQPDgCSC7EhFi501TwN22IWq6NxkkdTVcGvL0Gz+PvjcM3mo0xFfh9Ma1CWQYnE"
    "dGILEINBhzOKgbEwWOxaBDKMaLOPHd5lc/9nXmW8Sdh2nzMUZaF3lMktAgMBAAGjggF6"
    "MIIBdjAOBgNVHQ8BAf8EBAMCAQYwDwYDVR0TAQH/BAUwAwEB/zAdBgNVHQ4EFgQUK9Bp"
    "R5R2Cf70a40uQKb3R01/CF4wHwYDVR0jBBgwFoAUK9BpR5R2Cf70a40uQKb3R01/CF4w"
    "ggERBgNVHSAEggEIMIIBBDCCAQAGCSqGSIb3Y2QFATCB8jAqBggrBgEFBQcCARYeaHR0"
    "cHM6Ly93d3cuYXBwbGUuY29tL2FwcGxlY2EvMIHDBggrBgEFBQcCAjCBthqBs1JlbGlh"
    "bmNlIG9uIHRoaXMgY2VydGlmaWNhdGUgYnkgYW55IHBhcnR5IGFzc3VtZXMgYWNjZXB0"
    "YW5jZSBvZiB0aGUgdGhlbiBhcHBsaWNhYmxlIHN0YW5kYXJkIHRlcm1zIGFuZCBjb25k"
    "aXRpb25zIG9mIHVzZSwgY2VydGlmaWNhdGUgcG9saWN5IGFuZCBjZXJ0aWZpY2F0aW9u"
    "IHByYWN0aWNlIHN0YXRlbWVudHMuMA0GCSqGSIb3DQEBBQUAA4IBAQBcNplMLXi37Yyb"
    "3PN3m/J20ncwT8EfhYOFG5k9RzfyqZtAjizUsZAS2L70c5vu0mQPy3lPNNiiPvl4/2vI"
    "B+x9OYOLUyDTOMSxv5pPCmv/K/xZpwUJfBdAVhEedNO3iyM7R6PVbyTi69G3cN8PReEn"
    "yvFteO3ntRcXqNx+IjXKJdXZD9Zr1KIkIxH3oayPc4FgxhtbCS+SsvhESPBgOJ4V9T0m"
    "ZyCKM2r3DYLP3uujL/lTaltkwGMzd/c6ByxW69oPIQ7aunMZT7XZNn/Bh1XZp5m5MkL7"
    "2NVxnn6hUrcbvZNCJBIqxw8dtk2cXmPIS4AXUKqK1drk/NAJBzewdXUh";

TestPKI makeTestPKI(const std::string &keyType, const std::string &name) {
  TestPKI pki;
  pki.dir = ut::tmpDir() + "/" + name;
  REQUIRE(ut::makeDirs(pki.dir));
  const std::string d = pki.dir + "/";

  REQUIRE(ut::writeFile(d + "int.ext",
                        "basicConstraints=critical,CA:TRUE\n"
                        "keyUsage=critical,keyCertSign\n"
                        "1.2.840.113635.100.6.2.6=ASN1:NULL\n"));
  REQUIRE(ut::writeFile(d + "leaf.ext",
                        "basicConstraints=critical,CA:FALSE\n"
                        "keyUsage=critical,digitalSignature\n"
                        "extendedKeyUsage=critical,codeSigning\n"
                        "certificatePolicies=1.2.840.113635.100.5.1\n"
                        "1.2.840.113635.100.6.1.13=ASN1:NULL\n"));

  generateKey("rsa:2048", name + "/root.key");
  runOpenSSL({"req", "-x509", "-new", "-key", d + "root.key", "-out",
              d + "root.pem", "-subj", "/CN=Test Root CA/O=Test", "-days",
              "3650", "-addext", "basicConstraints=critical,CA:TRUE",
              "-addext", "keyUsage=critical,keyCertSign"});

  generateKey("rsa:2048", name + "/int.key");
  runOpenSSL({"req", "-new", "-key", d + "int.key", "-out", d + "int.csr",
              "-subj", "/CN=Test Developer ID CA/O=Test"});
  runOpenSSL({"x509", "-req", "-in", d + "int.csr", "-CA", d + "root.pem",
              "-CAkey", d + "root.key", "-set_serial", "2", "-days", "3650",
              "-extfile", d + "int.ext", "-out", d + "int.pem"});

  generateKey(keyType, name + "/leaf.key");
  runOpenSSL({"req", "-new", "-key", d + "leaf.key", "-out", d + "leaf.csr",
              "-subj",
              "/CN=Developer ID Application: Test (TEAM123456)"
              "/OU=TEAM123456/O=Test/C=US"});
  runOpenSSL({"x509", "-req", "-in", d + "leaf.csr", "-CA", d + "int.pem",
              "-CAkey", d + "int.key", "-set_serial", "3", "-days", "3650",
              "-extfile", d + "leaf.ext", "-out", d + "leaf.pem"});

  pki.rootPEM = d + "root.pem";
  pki.intermediatePEM = d + "int.pem";
  pki.leafPEM = d + "leaf.pem";
  pki.leafKey = d + "leaf.key";

  std::string key, leaf, intermediate, root;
  REQUIRE(ut::readFile(pki.leafKey, key));
  REQUIRE(ut::readFile(pki.leafPEM, leaf));
  REQUIRE(ut::readFile(pki.intermediatePEM, intermediate));
  REQUIRE(ut::readFile(pki.rootPEM, root));
  pki.identityPEM = d + "identity.pem";
  REQUIRE(ut::writeFile(pki.identityPEM, key + leaf + intermediate + root));

  REQUIRE(ut::writeFile(d + "chain.pem", intermediate + root));
  pki.identityP12 = d + "identity.p12";
  runOpenSSL({"pkcs12", "-export", "-inkey", pki.leafKey, "-in", pki.leafPEM,
              "-certfile", d + "chain.pem", "-out", pki.identityP12,
              "-passout", "pass:secret"});
  return pki;
}

std::string makeLeaf(const TestPKI &pki, const std::string &name,
                     const std::vector<std::string> &options,
                     const std::string &commonName) {
  const std::string d = pki.dir + "/";
  generateKey("ec:P-256", d.substr(ut::tmpDir().size() + 1) + name + ".key");
  runOpenSSL({"req", "-new", "-key", d + name + ".key", "-out",
              d + name + ".csr", "-subj",
              "/CN=" + commonName + "/OU=TEAM123456/O=Test/C=US"});
  std::vector<std::string> command = {
      "x509", "-req", "-in", d + name + ".csr", "-CA", pki.intermediatePEM,
      "-CAkey", d + "int.key", "-set_serial", "9", "-extfile", d + "leaf.ext",
      "-out", d + name + ".pem"};
  command.insert(command.end(), options.begin(), options.end());
  runOpenSSL(command);
  return d + name;
}

void writePKCS12(const TestPKI &pki, const std::string &key,
                 const std::string &certificate, const std::string &path,
                 const std::string &password) {
  runOpenSSL({"pkcs12", "-export", "-inkey", key, "-in", certificate,
              "-certfile", pki.dir + "/chain.pem", "-out", path, "-passout",
              "pass:" + password});
}

std::string makeApplePKI(const std::string &name) {
  const std::string openssl = requireOpenSSL();
  const std::string dir = ut::tmpDir() + "/" + name;
  const ut::RunResult result = ut::runProcess(
      {"/bin/sh", "-c", "exec bash \"$0\" \"$1\"",
       std::string(UT_COMMON_DIR) + "/tests/scripts/mkpki.sh", dir},
      {"PATH=" + openssl.substr(0, openssl.rfind('/')) +
       ":/usr/bin:/bin:/usr/local/bin"},
      std::string(), std::string(), /*timeoutSeconds=*/60);

  if (result.exitCode != 0)
    FAIL("mkpki.sh failed:\n" + result.err);

  return dir;
}

std::string makeCertificate(const std::string &name,
                            const std::string &issuer,
                            const std::string &ext,
                            const std::string &days,
                            const std::vector<std::string> &options,
                            const std::string &keyType) {
  const std::string d = ut::tmpDir() + "/";
  generateKey(keyType, name + ".key");
  REQUIRE(ut::writeFile(d + name + ".ext", ext));
  runOpenSSL({"req", "-new", "-key", d + name + ".key", "-out",
              d + name + ".csr", "-subj", "/CN=Test " + name + "/O=Test"});

  std::vector<std::string> command = {"x509", "-req", "-in",
                                       d + name + ".csr"};

  if (issuer.empty())
    command.insert(command.end(), {"-signkey", d + name + ".key"});
  else
    command.insert(command.end(), {"-CA", d + issuer + ".pem", "-CAkey",
                                   d + issuer + ".key", "-set_serial", "7"});

  command.insert(command.end(), {"-days", days, "-extfile",
                                 d + name + ".ext", "-out",
                                 d + name + ".pem"});
  command.insert(command.end(), options.begin(), options.end());
  runOpenSSL(command);

  runOpenSSL({"x509", "-in", d + name + ".pem", "-outform", "DER", "-out",
              d + name + ".der"});
  std::string der;
  REQUIRE(ut::readFile(d + name + ".der", der));
  return der;
}

} // namespace harness
