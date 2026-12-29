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

#include "program/program.h"

#include "files/bom.h"
#include "files/expand.h"
#include "files/flatten.h"
#include "files/payload.h"
#include "common/base/util/build-info.h"
#include "program/options.h"
#include "signature/signature.h"

namespace program {

namespace {

int runCommand(const Command &command, std::ostream &out, std::ostream &err) {
  if (isReceiptCommand(command.name)) {
    err << "pkgutil: --" << command.name
        << " needs the receipt database of an installed macOS and is not "
           "supported\n";
    return 2;
  }

  const std::vector<std::string> &operands = command.operands;

  if (command.name == "check-signature")
    return signature::checkSignature(operands[0], out, err);

  if (command.name == "expand" || command.name == "expand-full")
    return files::expandPackage(operands[0], operands[1],
                                command.name == "expand-full", out, err);

  if (command.name == "flatten" || command.name == "flatten-full")
    return files::flattenDirectory(operands[0], operands[1],
                                   command.name == "flatten-full", out, err);

  if (command.name == "bom")
    return files::extractBoms(operands[0], out, err);

  if (command.name == "payload-files")
    return files::listPayloadFiles(operands[0], out, err);

  err << "pkgutil: --" << command.name << " is not implemented\n";
  return 2;
}

} // unnamed namespace

int run(const std::vector<std::string> &args, std::ostream &out,
        std::ostream &err) {
  Options options;
  std::string error;

  if (!parseOptions(args, options, error)) {
    if (!error.empty())
      err << "pkgutil: " << error << "\n";

    err << Usage;
    return 1;
  }

  if (options.help) {
    err << Usage;
    return 0;
  }

  if (options.version) {
    out << util::formatBuildInfo("pkgutil");
    return 0;
  }

  if (options.commands.empty()) {
    err << Usage;
    return 1;
  }

  // Apple's pkgutil runs every command, also after a failure, with an empty
  // line between their outputs, and ends with 1 if one of them failed.
  bool failed = false;
  bool unsupported = false;

  for (size_t i = 0; i < options.commands.size(); ++i) {
    if (i > 0)
      out << "\n";

    const int status = runCommand(options.commands[i], out, err);
    out.flush();

    failed = failed || status == 1;
    unsupported = unsupported || status > 1;
  }

  return failed ? 1 : unsupported ? 2 : 0;
}

} // namespace program
