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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/formats/resources/app-icon.h"

#include <cmath>
#include <cstdlib>
#include <set>

#include "common/base/json/json.h"
#include "common/formats/resources/icns.h"

namespace resources {
namespace {

// "83.5x83.5" -> 83.5; 0 if it is not a square size.
double getPoints(const std::string &size) {
  const size_t x = size.find('x');

  if (x == std::string::npos || size.compare(0, x, size.substr(x + 1)) != 0)
    return 0;

  return std::strtod(size.substr(0, x).c_str(), nullptr);
}

// The names come from the catalog and become file names.
bool isFileName(const std::string &name) {
  return !name.empty() && name != "." && name != ".." &&
         name.find('/') == std::string::npos &&
         name.find('\\') == std::string::npos;
}

void selectMacIcon(const std::vector<IconImage> &images,
                   const std::string &name, IconSelection &selection) {
  std::set<std::string> types;

  for (const IconImage &image : images) {
    if (image.idiom != "mac" || image.hasAppearance ||
        !isFileName(image.filename))
      continue;

    const double points = getPoints(image.size);
    const char *type =
        points == std::floor(points) && points > 0 && points < 4096
            ? getIcnsType(static_cast<int>(points), image.scale)
            : nullptr;

    if (type && types.insert(type).second)
      selection.files.push_back(
          {image.filename, std::string(), type,
           static_cast<unsigned>(points) * image.scale});
  }

  if (!selection.files.empty()) {
    selection.infoPlist.set("CFBundleIconFile", plist::makeString(name));
    selection.infoPlist.set("CFBundleIconName", plist::makeString(name));
  }
}

plist::Value makeIconsValue(const std::vector<std::string> &files,
                            const std::string &name) {
  plist::Value list = plist::makeArray();

  for (const std::string &file : files)
    list.append(plist::makeString(file));

  plist::Value primary = plist::makeDict();
  primary.set("CFBundleIconFiles", list);
  primary.set("CFBundleIconName", plist::makeString(name));
  plist::Value icons = plist::makeDict();
  icons.set("CFBundlePrimaryIcon", primary);
  return icons;
}

void selectMobileIcon(const std::vector<IconImage> &images,
                      const std::string &name, bool iphone, bool ipad,
                      IconSelection &selection) {
  static const struct {
    const char *size;
    bool forPad;
  } Sizes[] = {{"60", false}, {"76", true}, {"83.5", true}};
  std::vector<std::string> phoneNames;
  std::vector<std::string> padNames;
  std::set<std::string> written;

  for (const auto &wanted : Sizes) {
    if (wanted.forPad ? !ipad : !iphone && !ipad)
      continue;

    const std::string base = name + wanted.size + "x" + wanted.size;
    bool found = false;

    for (const IconImage &image : images) {
      const bool universal =
          image.idiom == "universal" && image.platform == "ios";

      if ((image.idiom != (wanted.forPad ? "ipad" : "iphone") && !universal) ||
          image.hasAppearance || !isFileName(image.filename) ||
          getPoints(image.size) != std::strtod(wanted.size, nullptr) ||
          image.scale < 1 || image.scale > 3)
        continue;

      std::string file = base;

      if (image.scale > 1)
        file += "@" + std::to_string(image.scale) + "x";

      file += wanted.forPad ? "~ipad.png" : ".png";

      if (!written.insert(file).second)
        continue;

      found = true;
      selection.files.push_back(
          {image.filename, file, std::string(),
           static_cast<unsigned>(std::strtod(wanted.size, nullptr) *
                                     image.scale + 0.5)});
    }

    if (!found)
      continue;

    if (!wanted.forPad)
      phoneNames.push_back(base);

    padNames.push_back(base);
  }

  if (iphone && !phoneNames.empty())
    selection.infoPlist.set("CFBundleIcons",
                            makeIconsValue(phoneNames, name));

  if (ipad && !padNames.empty())
    selection.infoPlist.set("CFBundleIcons~ipad",
                            makeIconsValue(padNames, name));

  if (selection.files.empty()) {
    for (const IconImage &image : images) {
      if (getPoints(image.size) == 1024 && !image.filename.empty() &&
          (image.platform == "ios" || image.idiom == "ios-marketing"))
        selection.needsScaling = true;
    }
  }
}

} // unnamed namespace

bool parseIconSet(const std::string &contents, std::vector<IconImage> &images,
                  std::string &error) {
  images.clear();
  json::Value root;

  if (!json::parse(contents, root) || !root.isObject() ||
      !root["images"].isArray()) {
    error = "Contents.json of the icon set is not valid";
    return false;
  }

  const json::Value &list = root["images"];

  for (size_t i = 0; i < list.size(); ++i) {
    const json::Value &entry = list.values[i];
    IconImage image;
    image.idiom = entry["idiom"].string;
    image.platform = entry["platform"].string;
    image.size = entry["size"].string;
    image.scale = std::atoi(entry["scale"].string.c_str());
    image.filename = entry["filename"].string;
    image.hasAppearance = entry["appearances"].type != json::Value::NONE;

    if (image.scale == 0)
      image.scale = 1;

    images.push_back(image);
  }

  return true;
}

IconSelection selectAppIcon(const std::vector<IconImage> &images,
                            const std::string &name,
                            const std::string &platform, bool iphone,
                            bool ipad) {
  IconSelection selection;
  selection.infoPlist = plist::makeDict();

  if (platform == "macosx")
    selectMacIcon(images, name, selection);
  else
    selectMobileIcon(images, name, iphone, ipad, selection);

  return selection;
}

} // namespace resources
