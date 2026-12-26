/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

#include "plan/resources.h"

#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace plan {
namespace {

std::string getStem(const std::string &path) {
  const std::string name = util::getBaseName(path);
  return name.substr(0, name.rfind('.'));
}

} // unnamed namespace

bool readStringCatalog(const std::string &path,
                       std::vector<resources::LanguageTables> &tables,
                       std::vector<std::string> &warnings,
                       std::string &error) {
  util::Bytes data;

  if (!util::readRegularFile(path, data)) {
    error = path + ": unable to read the string catalog";
    return false;
  }

  std::vector<std::string> found;
  std::string message;

  if (!resources::compileStringCatalog(util::toString(data), tables, found,
                                       message)) {
    error = path + ": " + message;
    return false;
  }

  for (const std::string &warning : found)
    warnings.push_back(path + ": warning: " + warning);

  return true;
}

std::vector<std::string>
getStringCatalogFiles(const std::string &catalog, const std::string &dir,
                      const std::vector<resources::LanguageTables> &tables) {
  std::vector<std::string> files;

  for (const resources::LanguageTables &table : tables) {
    const std::string base = util::joinPath(
        util::joinPath(dir, table.folder), getStem(catalog));

    if (table.strings.size())
      files.push_back(base + ".strings");

    if (table.stringsDict.size())
      files.push_back(base + ".stringsdict");
  }

  return files;
}

} // namespace plan
