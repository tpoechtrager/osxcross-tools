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
 *  exception for OpenSSL; see csreq/COPYING.                          *
 ***********************************************************************/

#include "program/program.h"

#include <cerrno>
#include <iterator>

#include "common/base/platform/platform.h"
#include "common/base/util/build-info.h"
#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/requirements/requirements.h"
#include "program/options.h"

namespace program {

namespace {

const char *const Usage =
    "Usage: csreq [-v] -r requirement           # check\n"
    "       csreq [-v] -r requirement -t        # text output\n"
    "       csreq [-v] -r requirement -b output # binary output\n";

// Requirements, sets and the other blobs of code signatures start with these
// bytes.
bool isCompiled(const util::Bytes &data) {
  return data.size() >= 3 && data[0] == 0xfa && data[1] == 0xde &&
         data[2] == 0x0c;
}

int failCorrupted(std::ostream &err) {
  err << "error: invalid or corrupted code requirement(s)\n";
  return 1;
}

// The requirement of -r: the text after '=', or the content of a file or of
// the standard input, which is compiled or a source text. Returns the exit
// status.
int readRequirement(const std::string &argument, std::istream &in,
                    util::Bytes &blob, std::ostream &err) {
  util::Bytes data;

  if (!argument.empty() && argument[0] == '=') {
    data = util::toBytes(argument.substr(1));
  } else {
    if (argument == "-") {
      data.assign(std::istreambuf_iterator<char>(in),
                  std::istreambuf_iterator<char>());
    } else if (!util::readFile(argument, data)) {
      // Apple's csreq reads a directory as an empty text.
      if (errno != EISDIR) {
        err << argument << ": " << platform::getErrorMessage(errno) << "\n"
            << "invalid requirement specification\n";
        return 1;
      }

      data.clear();
    }

    if (isCompiled(data)) {
      const uint32_t magic = data.size() >= 4 ? blob::getMagic(data) : 0;

      if (magic != blob::MagicRequirement && magic != blob::MagicRequirements) {
        err << argument << ": not a recognized requirement file\n";
        return 1;
      }

      const uint32_t length =
          data.size() >= 8 ? util::readBE32(data.data() + 4) : 0;

      // Data after the blob is left out.
      if (length < 8 || length > data.size())
        return failCorrupted(err);

      data.resize(length);
      blob = data;
      return 0;
    }
  }

  std::string error;

  if (!requirements::compile(util::toString(data), blob, error)) {
    failCorrupted(err);
    // Apple's csreq indents the messages that have no line and column.
    err << "Requirement syntax error(s):\n"
        << (error.compare(0, 5, "line ") ? " " : "") << error << "\n";
    return 1;
  }

  return 0;
}

} // unnamed namespace

int run(const std::vector<std::string> &args, std::istream &in,
        std::ostream &out, std::ostream &err) {
  Options options;
  std::string error;

  if (!parseOptions(args, options, error)) {
    if (!error.empty())
      err << "csreq: " << error << "\n";

    err << Usage;
    return 2;
  }

  if (options.version) {
    out << util::formatBuildInfo("csreq");
    return 0;
  }

  if (!options.hasRequirement) {
    err << Usage;
    return 2;
  }

  util::Bytes blob;
  const int status = readRequirement(options.requirement, in, blob, err);

  if (status)
    return status;

  // A compiled requirement may be damaged; a set without entries is valid.
  std::string text;

  if (!requirements::decompile(blob, text, error))
    return failCorrupted(err);

  if (blob::getMagic(blob) == blob::MagicRequirement)
    text += '\n';
  else if (text.empty())
    text = "/* no requirements in set */\n";

  // As Apple's csreq, -t wins over -b: no file is written then.
  if (options.text) {
    out << text;
  } else if (options.hasBinary) {
    // Apple's csreq writes a file named "-", not the standard output.
    const std::string path =
        options.binary == "-" ? "./-" : options.binary;

    if (!util::writeFile(path, blob)) {
      err << platform::getErrorMessage(errno) << "\n";
      return 1;
    }
  } else if (options.verbose) {
    err << "valid\n";
  }

  return 0;
}

} // namespace program
