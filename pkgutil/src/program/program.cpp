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

  if (!options.hasCommand) {
    err << Usage;
    return 1;
  }

  if (isReceiptCommand(options.command)) {
    err << "pkgutil: --" << options.command
        << " needs the receipt database of an installed macOS and is not "
           "supported\n";
    return 2;
  }

  if (options.command == "check-signature")
    return signature::checkSignature(options.operands[0], out, err);

  if (options.command == "expand" || options.command == "expand-full")
    return files::expandPackage(options.operands[0], options.operands[1],
                                options.command == "expand-full", out, err);

  if (options.command == "flatten")
    return files::flattenDirectory(options.operands[0], options.operands[1],
                                   out, err);

  if (options.command == "bom")
    return files::extractBoms(options.operands[0], out, err);

  if (options.command == "payload-files")
    return files::listPayloadFiles(options.operands[0], out, err);

  err << "pkgutil: --" << options.command << " is not implemented\n";
  return 2;
}

} // namespace program
