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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#include "program/program.h"

#include "archive/create.h"
#include "archive/extract.h"
#include "common/base/macho/macho.h"
#include "common/base/platform/platform.h"
#include "copy/copy.h"
#include "filter/bom.h"
#include "program/console.h"
#include "program/options.h"

namespace program {

namespace {

// Reads what --arch and --bom name, before anything is written.
bool readFilters(Options &options, Console &console) {
  for (const std::string &name : options.archs) {
    filter::Cpu cpu;

    if (!macho::parseArchName(name, cpu.first, cpu.second)) {
      console.error("can't get arch info for '" + name + "'");
      console.error("Could not parse the Mach-O architectures to copy");
      return false;
    }

    options.cpus.push_back(cpu);
  }

  std::string error;

  if (!options.bom.empty() &&
      !filter::readBomPaths(options.bom, options.bomPaths, error)) {
    console.error(error);
    return false;
  }

  return true;
}

} // unnamed namespace

int run(const std::vector<std::string> &args, std::istream &in,
        std::ostream &out, std::ostream &err) {
  Options options;
  std::string error, value;
  const bool noRsrc = platform::getEnvironment("DITTONORSRC", value);
  const ParseResult parsed = parseOptions(args, noRsrc, options, error);
  Console console(err, options.verbosity);

  if (parsed != PARSED) {
    if (parsed != PRINT_USAGE)
      console.error(error);

    if (parsed != VALUE_ERROR)
      err << getUsage();

    return 1;
  }

  if (!readFilters(options, console))
    return 1;

  if (options.mode == CREATE) {
    archive::createArchive(options, console, out);
  } else if (options.mode == EXTRACT) {
    archive::extractArchives(options, console, in);
  } else {
    copy::copySources(options, console);
  }


  return console.failed ? 1 : 0;
}

} // namespace program
