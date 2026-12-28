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

#include "common/base/platform/platform.h"
#include "common/base/util/build-info.h"
#include "common/base/util/bytes.h"
#include "common/base/util/signing-time.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/archive/xar-sign.h"
#include "common/formats/archive/xar.h"
#include "common/formats/package/output.h"
#include "common/formats/package/signing.h"
#include "common/tls/tls.h"
#include "program/options.h"

namespace program {

namespace {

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

  package::SigningRequest request;
  request.identity.name = options.identity;
  request.identity.keychains = options.keychains;
  request.identity.certificates = options.certificates;
  request.identity.passwordVariable = "OSXCROSS_TOOLS_PRODUCTSIGN_PASSWORD";
  request.identity.passwordFileVariable =
      "OSXCROSS_TOOLS_PRODUCTSIGN_PASSWORD_FILE";
  request.timestamp = options.timestamp;
  request.timestampVariable = "OSXCROSS_TOOLS_PRODUCTSIGN_TIMESTAMP_URL";
  request.timestampURL = options.timestampURL;
  request.connector = &tls::getConnector();

  if (!util::getSigningTime(request.signingTime, error))
    return fail(err, error);

  package::InstallerSigning signing;

  if (!signing.prepare(request, error))
    return fail(err, error);

  archive::FileSource source;

  if (!source.open(options.input, error))
    return fail(err, error);

  archive::XarReader reader;

  if (!reader.open(source, error))
    return fail(err, "Can't read input product archive \"" + options.input +
                         "\"");

  // Apple's tool asks for the identity first, so its answer is not known.
  if (!reader.find("Distribution") && !reader.find("PackageInfo"))
    err << "productsign: warning: \"" << options.input
        << "\" is a XAR archive but not a package: it has no Distribution "
           "or PackageInfo file\n";

  if (hasStapledTicket(source))
    err << "productsign: warning: the stapled notarization ticket of the "
           "input is not kept; the signed package has to be notarized again\n";

  if (options.timestamp)
    err << "productsign: using timestamp authority for signature\n";

  const std::vector<x509::Certificate> &chain =
      signing.getSigner().identity.chain;
  err << "productsign: signing product with identity \""
      << chain.front().commonName << "\" from keychain "
      << signing.getSigner().keychain << "\n";

  for (size_t i = 1; i < chain.size(); ++i)
    err << "productsign: adding certificate \"" << chain[i].commonName
        << "\"\n";

  uint64_t device = 0, file = 0;
  package::FileList inputs = signing.getInputs();

  if (source.getIdentity(device, file))
    inputs.push_back(std::make_pair(device, file));

  package::PackageOutput result(options.output, inputs);

  if (!archive::signXar(source, signing.getSettings(), result, error))
    return fail(err, result.getError().empty() ? error : result.getError());

  if (!result.commit(error))
    return fail(err, error);

  err << "productsign: Wrote signed product archive to " << options.output
      << "\n";
  return 0;
}

} // namespace program
