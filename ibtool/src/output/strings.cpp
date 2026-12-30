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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "output/strings.h"

#include "common/base/plist/plist.h"
#include "output/names.h"

namespace output {

bool parseStringsArgument(const std::string &argument, StringsFile &file) {
  const size_t colon = argument.find(':');
  if (colon == std::string::npos || colon + 1 == argument.size())
    return false;
  file.language = argument.substr(0, colon);
  file.path = argument.substr(colon + 1);
  return isFileName(file.language);
}

std::string writeStringsList(const std::vector<StringsFile> &files) {
  plist::Value list = plist::makeDict();
  for (const StringsFile &file : files)
    list.set(file.language, plist::makeString(file.path));
  return plist::writeBinary(list);
}

bool readStringsList(const std::string &data,
                     std::vector<StringsFile> &files) {
  plist::Value list;
  if (!plist::parse(data, list) || !list.isDict())
    return false;
  for (size_t i = 0; i < list.size(); ++i) {
    // The compile step notes absolute paths, so that the folder of the link
    // does not matter.
    const std::string &path = list.values[i].string;
    if (!list.values[i].isString() || !isFileName(list.keys[i]) ||
        path.empty() || path[0] != '/' ||
        path.find('\0') != std::string::npos)
      return false;
    files.push_back(StringsFile{list.keys[i], list.values[i].string});
  }
  return true;
}

} // namespace output
