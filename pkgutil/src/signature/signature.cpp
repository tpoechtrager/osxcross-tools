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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/

#include "signature/signature.h"

#include <cerrno>
#include <chrono>
#include <cstdio>

#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/base/util/civil-time.h"
#include "common/base/util/file.h"
#include "common/codesign/ticket/ticket.h"
#include "common/crypto/crypto.h"
#include "common/crypto/x509/x509.h"
#include "common/formats/archive/apple-roots.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/archive/timestamp-roots.h"
#include "common/formats/archive/xar-signature.h"
#include "common/formats/archive/xar-ticket.h"
#include "common/formats/archive/xar.h"

namespace signature {

namespace {

const char *const Indent = "   ";

// "2036-12-18 22:27:55 +0000" for seconds since 1970 (UTC).
std::string formatTime(int64_t seconds) {
  const util::CivilTime time = util::toCivilTime(seconds);
  char buffer[64];
  snprintf(buffer, sizeof(buffer), "%04lld-%02d-%02d %02d:%02d:%02d +0000",
           static_cast<long long>(time.year), time.month, time.day,
           time.hour, time.minute, time.second);
  return buffer;
}

// The SHA-256 as pairs of hexadecimal digits, with 22 bytes in the first
// line (each followed by a space) and the rest in the second.
void printFingerprint(const util::Bytes &der, std::ostream &out) {
  const util::Bytes digest = crypto::hash(crypto::SHA256, der);
  static const char Digits[] = "0123456789ABCDEF";
  const std::string prefix = std::string(Indent) + "        ";
  out << prefix;

  for (size_t i = 0; i < digest.size(); ++i) {
    if (i == 22)
      out << "\n" << prefix;

    out << Digits[digest[i] >> 4] << Digits[digest[i] & 15];

    if (i < 22)
      out << ' ';
    else if (i + 1 != digest.size())
      out << ' ';
  }

  out << "\n";
}

// Apple's pkgutil prints the time also for an untrusted signer.
void printTimestamp(const archive::XarSignatureDetail &detail,
                    std::ostream &out) {
  if (detail.timestamp != 0 && detail.timestampTrusted)
    out << Indent << "Signed with a trusted timestamp on: "
        << formatTime(detail.timestamp) << "\n";
}

// Apple's pkgutil leaves out the end of the validity of a certificate that is
// not valid now, also of one that is not valid yet.
void printChain(const std::vector<x509::Certificate> &chain, int64_t now,
                std::ostream &out) {
  out << Indent << "Certificate Chain:\n";

  for (size_t i = 0; i < chain.size(); ++i) {
    out << Indent << " " << (i + 1) << ". " << chain[i].commonName << "\n";

    if (chain[i].notBefore <= now && now <= chain[i].notAfter)
      out << Indent << "    Expires: " << formatTime(chain[i].notAfter)
          << "\n";

    out << Indent << "    SHA256 Fingerprint:\n";
    printFingerprint(chain[i].der, out);

    if (i + 1 != chain.size())
      out << Indent << "    " << std::string(72, '-') << "\n";
  }

  out << "\n";
}

// Whether the package has a ticket of the notary service that is signed under
// one of 'roots' and names this package.
bool isNotarized(const archive::XarReader &reader,
                 const std::vector<util::Bytes> &roots) {
  const util::Bytes &digest = reader.tocDigest();
  util::Bytes data;
  ticket::Ticket ticket;
  std::string error;

  return archive::readXarTicket(reader.getSource(), data, error) &&
         !data.empty() && ticket::parse(data, ticket, error) &&
         ticket::verify(ticket, roots, error) &&
         ticket::contains(ticket,
                          digest.size() == 20 ? crypto::SHA1 : crypto::SHA256,
                          digest);
}

// Adds the roots of the file named by OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS. An
// unset or empty variable adds none.
bool readExtraRoots(std::vector<util::Bytes> &roots, std::string &error) {
  std::string path;

  if (!platform::getEnvironment("OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS", path) ||
      path.empty())
    return true;

  const std::string prefix =
      "OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS: " + path + ": ";
  util::Bytes data;

  if (!util::readFile(platform::normalizePath(path), data)) {
    error = prefix + platform::getErrorMessage(errno);
    return false;
  }

  x509::KeyFile contents;
  std::string reason;

  if (x509::readKeyFile(data, "", contents, reason) != x509::PKCS12_OK) {
    error = prefix + reason;
    return false;
  }

  if (contents.certificates.empty()) {
    error = prefix + "no certificate in the file";
    return false;
  }

  for (const x509::Certificate &certificate : contents.certificates)
    roots.push_back(certificate.der);

  return true;
}

} // unnamed namespace

std::vector<util::Bytes> getTicketRoots() {
  std::vector<util::Bytes> roots;

  for (const archive::AppleRootCertificate &root :
       archive::getAppleRootCertificates())
    roots.push_back(root.der);

  return roots;
}

int checkSignature(const std::string &path, std::ostream &out,
                   std::ostream &err,
                   const std::vector<util::Bytes> &ticketRoots) {
  std::vector<util::Bytes> extraRoots;
  std::string error;

  if (!readExtraRoots(extraRoots, error)) {
    err << "pkgutil: " << error << "\n";
    return 1;
  }

  const std::string name = util::getBaseName(path);
  platform::FileInfo info;

  if (!platform::getFileInfo(platform::normalizePath(path), true, info)) {
    err << "Package does not exist: " << path << "\n";
    return 1;
  }

  archive::FileSource source;
  archive::XarReader reader;

  if (info.type != platform::FILE_REGULAR ||
      !source.open(platform::normalizePath(path), error) ||
      !reader.open(source, error)) {
    err << "Could not open package: " << path << "\n";
    return 1;
  }

  out << "Package \"" << name << "\":\n";

  if (reader.signatureElements().empty()) {
    out << Indent << "Status: no signature\n";
    return 1;
  }

  const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  archive::XarSignatureDetail detail;
  std::string reason;
  bool software = false;
  // Apple's pkgutil refuses expired certificates, which xc-unpack accepts
  // for old packages. It accepts a CMS signature alone without a time-stamp,
  // but for Apple's own packages the stricter rule stays.
  archive::XarTrust trust = archive::getAppleSoftwareUpdateTrust(now);
  trust.allowExpired = false;
  trust.oldPackageForms = true;
  trust.otherTimestamps = archive::getOtherTimestampServices();
  archive::XarSignatureStatus status =
      archive::inspectXarSignature(reader, trust, detail, reason);

  if (status == archive::XAR_SIGNATURE_VALID) {
    software = true;
  } else if (status != archive::XAR_SIGNATURE_INVALID && !detail.expired) {
    trust = archive::getInstallerTrust(now, extraRoots);
    trust.allowExpired = false;
    trust.cmsNeedsTimestamp = false;
    trust.otherTimestamps = archive::getOtherTimestampServices();
    status = archive::inspectXarSignature(reader, trust, detail, reason);
  }

  if (status == archive::XAR_SIGNATURE_VALID ||
      status == archive::XAR_SIGNATURE_UNTRUSTED) {
    // The data of the members is covered by the checksums of the table.
    std::string memberError;

    if (!archive::verifyXarMembers(reader, memberError)) {
      out << Indent << "Status: package is invalid (checksum did not "
                       "verify)\n";
      return 1;
    }
  }

  if (status == archive::XAR_SIGNATURE_VALID) {
    bool extra = false;

    for (const util::Bytes &root : extraRoots)
      extra = extra || (!detail.path.empty() && detail.path.back().der == root);

    out << Indent << "Status: "
        << (software ? "signed Apple Software"
                     : extra ? "signed by a certificate trusted on this system"
                             : "signed by a developer certificate issued by "
                               "Apple for distribution")
        << "\n";

    if (isNotarized(reader, ticketRoots))
      out << Indent
          << "Notarization: trusted by the Apple notary service\n";

    printTimestamp(detail, out);
    printChain(detail.path, now, out);
    return 0;
  }

  // Apple's pkgutil calls a signature with the time-stamp of a service that
  // it does not trust invalid.
  if (status == archive::XAR_SIGNATURE_UNTRUSTED &&
      !(detail.timestamp != 0 && !detail.timestampTrusted)) {
    out << Indent << "Status: "
        << (detail.expired ? "signed by a certificate that has since expired"
                           : "signed by untrusted certificate")
        << "\n";
    printTimestamp(detail, out);
    printChain(detail.expired ? detail.path : detail.chain, now, out);
    return 1;
  }

  out << Indent << "Status: invalid signature\n";
  return 1;
}

} // namespace signature
