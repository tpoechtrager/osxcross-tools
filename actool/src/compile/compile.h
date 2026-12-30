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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_ACTOOL_COMPILE_COMPILE_H
#define OSXCROSS_ACTOOL_COMPILE_COMPILE_H

// Compiles asset catalogs in memory; common/base/util/publisher.h writes the
// files.

#include <string>
#include <vector>

#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"
#include "compile/symbols.h"
#include "program/options.h"
#include "report/report.h"

namespace compile {

// A file next to Assets.car.
struct LooseFile {
  std::string name;
  util::Bytes data;
  std::string source; // the file name in the set
};

struct Compilation {
  std::vector<LooseFile> loose;
  // The files that the app icon can have next to Assets.car.
  std::vector<std::string> iconNames;
  // Those of the app icons that are not selected.
  std::vector<std::string> otherIconNames;
  // The names of all files next to Assets.car that the catalogs ask for, also
  // of those that could not be made.
  std::vector<std::string> looseNames;
  // Assets.car; empty if no set has anything for the platform.
  util::Bytes car;
  plist::Value partialPlist = plist::makeDict();
  // What the generated symbols name: the sets that are in the app.
  std::vector<SymbolAsset> assets;
  // The catalogs and everything in them, for the dependencies.
  std::vector<std::string> inputs;
};

// 'catalogs' are absolute paths. The result is to be used only if the report
// has not failed.
void compileCatalogs(const program::Options &options,
                     const std::vector<std::string> &catalogs,
                     report::Report &report, Compilation &compilation);

} // namespace compile

#endif // OSXCROSS_ACTOOL_COMPILE_COMPILE_H
