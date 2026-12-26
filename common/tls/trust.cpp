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

#include "common/tls/tls.h"

#include "common/base/util/file.h"

namespace tls {

namespace {

const char *const PEMStart = "-----BEGIN ";

// The root certificates of the systems, in one file: Debian, Arch and others;
// Fedora; openSUSE; RHEL; macOS, OpenBSD, FreeBSD and Alpine; the package of
// FreeBSD; NetBSD.
const char *const RootFiles[] = {
    "/etc/ssl/certs/ca-certificates.crt",
    "/etc/pki/tls/certs/ca-bundle.crt",
    "/etc/ssl/ca-bundle.pem",
    "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",
    "/etc/ssl/cert.pem",
    "/usr/local/share/certs/ca-root-nss.crt",
    "/etc/openssl/certs/ca-certificates.crt"};

bool readRoots(const std::string &path, std::string &roots) {
  util::Bytes data;

  if (!util::readFile(path, data))
    return false;

  roots = util::toString(data);
  return roots.find(PEMStart) != std::string::npos;
}

} // unnamed namespace

bool findTrust(Trust &trust, std::string &error) {
  trust = Trust();
  std::string path;

  // Only this file then, as with OpenSSL's own tools.
  if (platform::getEnvironment("SSL_CERT_FILE", path) && !path.empty()) {
    if (readRoots(platform::normalizePath(path), trust.roots))
      return true;

    error = "SSL_CERT_FILE: cannot read certificates from " + path;
    return false;
  }

  if (platform::canCheckServerChain()) {
    trust.bySystem = true;
    return true;
  }

  for (const char *file : RootFiles) {
    if (readRoots(file, trust.roots))
      return true;
  }

  error = "cannot find the root certificates of the system; set "
          "SSL_CERT_FILE to a file with root certificates in PEM";
  return false;
}

} // namespace tls
