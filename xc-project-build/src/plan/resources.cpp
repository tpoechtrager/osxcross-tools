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
#include "common/formats/resources/icns.h"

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

std::string findIconSet(const std::string &catalog, const std::string &name) {
  std::vector<std::string> entries;

  if (!util::listDirectory(catalog, entries))
    return std::string();

  for (const std::string &entry : entries) {
    const std::string path = util::joinPath(catalog, entry);

    if (util::isSymlink(path) || !util::isDirectory(path))
      continue;

    if (entry == name + ".appiconset")
      return path;

    const std::string found = findIconSet(path, name);

    if (!found.empty())
      return found;
  }

  return std::string();
}

resources::IconSelection selectIconFiles(const std::string &set,
                                         const std::string &name,
                                         const settings::Table &table,
                                         std::vector<std::string> &warnings,
                                         std::string &error) {
  resources::IconSelection selection;
  const std::string contents = util::joinPath(set, "Contents.json");
  util::Bytes data;
  std::vector<resources::IconImage> images;
  std::string message;

  if (!util::readRegularFile(contents, data) ||
      !resources::parseIconSet(util::toString(data), images, message)) {
    error = contents + ": " +
            (message.empty() ? "unable to read the file" : message);
    return selection;
  }

  const std::string platform = table.get("PLATFORM_NAME");

  if (platform != "macosx" && platform != "iphoneos" &&
      platform != "iphonesimulator") {
    warnings.push_back(set + ": warning: app icons are not supported for " +
                       platform);
    return selection;
  }

  bool iphone;
  bool ipad;

  // "1,2", where 1 is iPhone and 2 iPad.
  const std::string families = table.get("TARGETED_DEVICE_FAMILY");
  iphone = families.find('1') != std::string::npos;
  ipad = families.find('2') != std::string::npos;

  if (!iphone && !ipad)
    iphone = true;

  selection =
      resources::selectAppIcon(images, name, platform, iphone, ipad);
  std::vector<resources::IconSelection::File> files;

  for (const resources::IconSelection::File &file : selection.files) {
    const std::string source = util::joinPath(set, file.source);
    util::Bytes png;
    unsigned width = 0;
    unsigned height = 0;

    if (!util::readRegularFile(source, png) ||
        !resources::getPngSize(util::toString(png), width, height)) {
      warnings.push_back(source + ": warning: not a PNG file, left out of "
                                  "the app icon");
    } else if (width != file.pixels || height != file.pixels) {
      warnings.push_back(source + ": warning: the image is " +
                         std::to_string(width) + "x" + std::to_string(height) +
                         " pixels, not " + std::to_string(file.pixels) + "x" +
                         std::to_string(file.pixels) +
                         ", left out of the app icon");
    } else {
      files.push_back(file);
    }
  }

  selection.files = files;

  if (selection.files.empty()) {
    selection.infoPlist = plist::makeDict();
    warnings.push_back(
        set + ": warning: " +
        (selection.needsScaling
             ? "the app icon has only one large image, which xc-project-build "
               "cannot scale; give the single sizes"
             : "the app icon set has no image for this platform"));
  }

  return selection;
}

std::vector<std::string>
getIconOutputs(const resources::IconSelection &selection,
               const std::string &name, const std::string &dir) {
  std::vector<std::string> outputs;

  for (const resources::IconSelection::File &file : selection.files) {
    if (file.name.empty()) {
      outputs.push_back(util::joinPath(dir, name + ".icns"));
      break;
    }

    outputs.push_back(util::joinPath(dir, file.name));
  }

  return outputs;
}

} // namespace plan
