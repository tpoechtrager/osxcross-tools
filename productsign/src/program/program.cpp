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
 *  exception for OpenSSL; see productsign/COPYING.                    *
 ***********************************************************************/

#include "program/program.h"

#include <cerrno>
#include <cstring>

#include "common/base/http/http.h"
#include "common/base/platform/platform.h"
#include "common/base/util/build-info.h"
#include "common/base/util/bytes.h"
#include "common/base/util/signing-time.h"
#include "common/base/util/text.h"
#include "common/crypto/cms/timestamp-client.h"
#include "common/crypto/identity/lookup.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/archive/xar-sign.h"
#include "common/formats/archive/xar.h"
#include "common/formats/package/output.h"
#include "common/tls/tls.h"
#include "program/options.h"

namespace program {

namespace {

// The time-stamp authority that productsign uses (as codesign does: the
// authority of the token in a package of productsign was not named).
const char *const DefaultTimestampURL = "http://timestamp.apple.com/ts01";
const double TimestampTimeoutSeconds = 15;

// The extended key usages of the installer signing certificates: Developer
// ID Installer and the installer of the Mac App Store.
bool isInstallerCertificate(const x509::Certificate &leaf) {
  return leaf.extendedKeyUsages.count("1.2.840.113635.100.4.13") != 0 ||
         leaf.extendedKeyUsages.count("1.2.840.113635.100.4.9") != 0;
}

identity::LookupPolicy getLookupPolicy() {
  identity::LookupPolicy policy;
  policy.passwordVariable = "OSXCROSS_TOOLS_PRODUCTSIGN_PASSWORD";
  policy.passwordFileVariable = "OSXCROSS_TOOLS_PRODUCTSIGN_PASSWORD_FILE";
  policy.isEligible = isInstallerCertificate;
  policy.ineligibleMessage = "the identity is not an installer identity";
  return policy;
}

// Appends the certificates that --cert names to the chain of the identity, as
// far as it does not have them already.
bool addCertificates(const std::vector<std::string> &names,
                     const std::vector<std::string> &keychains,
                     x509::Identity &identity, std::string &error) {
  std::vector<x509::Certificate> found;

  for (const std::string &name : names) {
    bool inChain = false;

    for (const x509::Certificate &certificate : identity.chain)
      inChain = inChain || util::asciiLower(certificate.commonName) ==
                               util::asciiLower(name);

    if (!inChain && !identity::findCertificates(name, keychains,
                                                getLookupPolicy(), found,
                                                error))
      return false;
  }

  for (const x509::Certificate &certificate : found) {
    bool present = false;

    for (const x509::Certificate &other : identity.chain)
      present = present || other.der == certificate.der;

    if (!present)
      identity.chain.push_back(certificate);
  }

  return true;
}

const char *describeTimestamp(cms::TimestampOutcome outcome) {
  switch (outcome) {
  case cms::TIMESTAMP_OK:
    return "";
  case cms::TIMESTAMP_TIMED_OUT:
    return "the timestamp service did not answer in time";
  case cms::TIMESTAMP_REJECTED:
  case cms::TIMESTAMP_TOKEN_WRONG_NONCE:
    return "the timestamp request was rejected";
  case cms::TIMESTAMP_TOKEN_UNTRUSTED:
    return "the timestamp is not trusted";
  case cms::TIMESTAMP_TOKEN_BAD_TIME:
  case cms::TIMESTAMP_TOKEN_BAD_ALGORITHM:
  case cms::TIMESTAMP_TOKEN_WRONG_IMPRINT:
    return "the timestamp is not valid";
  default:
    return "the timestamp service is not available";
  }
}

// Whether stapler has appended a notarization ticket to the package: the
// file then ends with the ticket and 16 bytes, "t8lr", the version, the type
// 2 and the length of the ticket (little-endian; measured with a notarized
// package).
bool hasStapledTicket(const archive::Source &source) {
  uint8_t trailer[16];
  std::string error;

  if (source.size() < sizeof(trailer) ||
      !source.read(source.size() - sizeof(trailer), trailer, sizeof(trailer),
                   error))
    return false;

  const uint32_t length = util::readLE32(trailer + 8);
  return !memcmp(trailer, "t8lr", 4) && util::readLE16(trailer + 6) == 2 &&
         length != 0 && length <= source.size() - sizeof(trailer);
}

int fail(std::ostream &err, const std::string &message) {
  err << "productsign: error: " << message << "\n";
  return 1;
}

} // unnamed namespace

int run(const std::vector<std::string> &args, std::ostream &out,
        std::ostream &err) {
  Options options;
  std::string error;

  if (!parseOptions(args, options, error)) {
    if (error.compare(0, 7, "error: ") == 0) {
      err << "productsign: " << error << "\n";
      return 1;
    }

    if (!error.empty())
      err << "productsign: " << error << "\n";

    err << Usage;
    return 1;
  }

  if (options.version) {
    out << util::formatBuildInfo("productsign");
    return 0;
  }

  platform::FileInfo input, output;

  if (!platform::getFileInfo(options.input, true, input))
    return fail(err, "input product archive \"" + options.input +
                         "\" not found.");

  if (options.input == options.output ||
      (platform::getFileInfo(options.output, true, output) &&
       output.device == input.device && output.file == input.file))
    return fail(err,
                "input and output product archive paths cannot be the same.");

  if (input.type != platform::FILE_REGULAR)
    return fail(err, "\"" + options.input +
                         "\" is not a package format which supports "
                         "signing.\n");

  if (platform::getFileInfo(options.output, true, output) &&
      output.type == platform::FILE_DIRECTORY)
    return fail(err, "The output path must be a file.");

  x509::Identity identity;
  std::string keychain;
  std::vector<std::string> keychains;

  for (const std::string &path : options.keychains)
    keychains.push_back(platform::normalizePath(path));

  if (!identity::findIdentity(options.identity, keychains, getLookupPolicy(),
                              identity, error, &keychain)) {
    // The lookup says why: a missing identity has Apple's message.
    if (error == options.identity + ": no identity found") {
      std::string text = "Could not find appropriate signing identity for "
                         "\xe2\x80\x9c" + options.identity + "\xe2\x80\x9d";

      if (!options.keychains.empty())
        text += " in keychain at \xe2\x80\x9c" + options.keychains.back() +
                "\xe2\x80\x9d";

      return fail(err, text + ".");
    }

    return fail(err, error);
  }

  if (!addCertificates(options.certificates, keychains, identity, error))
    return fail(err, error);

  archive::FileSource source;

  if (!source.open(options.input, error))
    return fail(err, error);

  archive::XarReader reader;

  if (!reader.open(source, error))
    return fail(err, "Can't read input product archive \"" + options.input +
                         "\"");

  if (hasStapledTicket(source))
    err << "productsign: warning: the stapled notarization ticket of the "
           "input is not kept; the signed package has to be notarized again\n";

  archive::XarSignSettings settings;
  settings.identity = &identity;

  if (!util::getSigningTime(settings.signingTime, error))
    return fail(err, error);

  if (options.timestamp) {
    std::string text = DefaultTimestampURL;
    platform::getEnvironment("OSXCROSS_TOOLS_PRODUCTSIGN_TIMESTAMP_URL",
                             text);

    if (!options.timestampURL.empty())
      text = options.timestampURL;

    http::URL url;

    if (!http::parseURL(text, url))
      return fail(err, "only HTTP timestamp URLs are supported");

    if (url.secure && !tls::getConnector().isAvailable(error))
      return fail(err, "https is not possible: " + error);

    // DigiCert and Sectigo refuse a request that names the policy.
    const bool apple = text == DefaultTimestampURL;

    err << "productsign: using timestamp authority for signature\n";
    settings.timestamper = [url, apple](const util::Bytes &signature,
                                 util::Bytes &token, std::string &message) {
      std::string detail;
      const cms::TimestampOutcome outcome = cms::requestTimestamp(
          url, crypto::SHA256, signature, TimestampTimeoutSeconds, token,
          detail, /*withPolicy=*/apple, &tls::getConnector());
      message = describeTimestamp(outcome);

      if (outcome == cms::TIMESTAMP_UNAVAILABLE && url.secure &&
          !detail.empty())
        message += ": " + detail;

      return outcome == cms::TIMESTAMP_OK;
    };
  }

  err << "productsign: signing product with identity \""
      << identity.chain.front().commonName << "\" from keychain " << keychain
      << "\n";

  for (size_t i = 1; i < identity.chain.size(); ++i)
    err << "productsign: adding certificate \""
        << identity.chain[i].commonName << "\"\n";

  uint64_t device = 0, file = 0;
  std::vector<std::pair<uint64_t, uint64_t> > inputs;

  if (source.getIdentity(device, file))
    inputs.push_back(std::make_pair(device, file));

  package::PackageOutput result(options.output, inputs);

  if (!archive::signXar(source, settings, result, error))
    return fail(err, result.getError().empty() ? error : result.getError());

  if (!result.commit(error))
    return fail(err, error);

  err << "productsign: Wrote signed product archive to " << options.output
      << "\n";
  return 0;
}

} // namespace program
