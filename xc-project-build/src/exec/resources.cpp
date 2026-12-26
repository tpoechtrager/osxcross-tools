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

#include "exec/resources.h"

#include <cstddef>

#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/formats/resources/icns.h"
#include "plan/resources.h"

namespace exec {
namespace {

bool writeOutput(const std::string &path, const std::string &content,
                 std::string &error) {
  if (!util::makeDirectories(util::getDirName(path)) ||
      !util::writeFile(path, util::toBytes(content))) {
    error = "unable to write '" + path + "'";
    return false;
  }

  return true;
}

// The value of an option.
std::string getOption(const std::vector<std::string> &args,
                      const std::string &option) {
  for (size_t i = 0; i + 1 < args.size(); ++i) {
    if (args[i] == option)
      return args[i + 1];
  }

  return std::string();
}

} // unnamed namespace

bool runStringCatalog(const std::vector<std::string> &args,
                      std::string &error) {
  const std::string dir = getOption(args, "--output-directory");

  if (dir.empty()) {
    error = "builtin-xcstringstool: --output-directory is missing";
    return false;
  }

  const std::string &catalog = args.back();
  std::vector<resources::LanguageTables> tables;
  std::vector<std::string> warnings;

  if (!plan::readStringCatalog(catalog, tables, warnings, error))
    return false;

  const std::vector<std::string> files =
      plan::getStringCatalogFiles(catalog, dir, tables);
  size_t next = 0;

  for (const resources::LanguageTables &table : tables) {
    for (const plist::Value *value : {&table.strings, &table.stringsDict}) {
      if (value->size() &&
          !writeOutput(files[next++], plist::writeXML(*value), error))
        return false;
    }
  }

  return true;
}

bool runAppIcon(const std::vector<std::string> &args,
                const settings::Table &table, std::string &error) {
  const std::string name = getOption(args, "--app-icon");
  const std::string dir = getOption(args, "--compile");
  const std::string partial = getOption(args, "--output-partial-info-plist");

  if (args.size() < 2 || name.empty() || dir.empty() || partial.empty()) {
    error = "builtin-actool: missing arguments";
    return false;
  }

  const std::string set = plan::findIconSet(args[1], name);
  std::vector<std::string> warnings;
  const resources::IconSelection selection =
      plan::selectIconFiles(set, name, table, warnings, error);

  if (!error.empty())
    return false;

  std::vector<resources::IcnsElement> elements;

  for (const resources::IconSelection::File &file : selection.files) {
    util::Bytes data;

    if (!util::readRegularFile(util::joinPath(set, file.source), data)) {
      error = "unable to read '" + util::joinPath(set, file.source) + "'";
      return false;
    }

    if (file.name.empty())
      elements.push_back({file.type, util::toString(data)});
    else if (!writeOutput(util::joinPath(dir, file.name),
                          util::toString(data), error))
      return false;
  }

  if (!elements.empty() &&
      !writeOutput(util::joinPath(dir, name + ".icns"),
                   resources::writeIcns(elements), error))
    return false;

  return writeOutput(partial, plist::writeXML(selection.infoPlist), error);
}

} // namespace exec
