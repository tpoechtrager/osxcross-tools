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
 *  exception for OpenSSL; see hdiutil/COPYING.                       *
 ***********************************************************************/

#include "output/report.h"

#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"

namespace output {

std::string addExtension(const std::string &path) {
  const std::string extension = ".dmg";

  if (path.size() >= extension.size()) {
    std::string end = path.substr(path.size() - extension.size());

    for (char &c : end) {
      if (c >= 'A' && c <= 'Z')
        c = static_cast<char>(c - 'A' + 'a');
    }

    if (end == extension)
      return path;
  }

  return path + extension;
}

void Progress::report(uint64_t done, uint64_t total) {
  if (total == 0) {
    out << "PERCENT:-1.000000" << std::endl;
    return;
  }

  const int percent = static_cast<int>(100.0 * done / total);

  if (percent == last)
    return;

  last = percent;
  out << "PERCENT:" << std::to_string(100.0 * done / total) << std::endl;
}

diskimage::Progress Progress::callback() {
  return [this](uint64_t done, uint64_t total) { report(done, total); };
}

void printCreated(std::ostream &out, const std::string &image, bool plist) {
  // Not lexically: "link/../image" is not beside the link.
  const std::string path = platform::getRealPath(image);

  if (!plist) {
    out << "created: " << path << std::endl;
    return;
  }

  plist::Value list = plist::makeArray();
  list.append(plist::makeString(path));
  out << plist::writeXML(list);
}

} // namespace output
