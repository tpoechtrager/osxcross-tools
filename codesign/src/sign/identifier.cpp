/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "sign/identifier.h"

#include <cctype>

#include "plist/plist.h"

namespace sign {

namespace {

bool isDigit(char c) { return isdigit(static_cast<unsigned char>(c)) != 0; }

} // unnamed namespace

std::string getCanonicalName(const std::string &fileName) {
  const size_t dot = fileName.rfind('.');

  if (dot == std::string::npos || dot + 1 == fileName.size())
    return fileName;

  if (isDigit(fileName[dot + 1]) && !(dot > 0 && isDigit(fileName[dot - 1])))
    return fileName;

  return fileName.substr(0, dot);
}

std::string deriveIdentifier(const std::string &fileName,
                             const std::string &prefix,
                             const util::Bytes &infoPlist,
                             const util::Bytes &uuid) {
  plist::Value info;

  if (!infoPlist.empty() && plist::parse(util::toString(infoPlist), info) &&
      info["CFBundleIdentifier"].isString() &&
      !info["CFBundleIdentifier"].string.empty())
    return info["CFBundleIdentifier"].string;

  std::string identifier = getCanonicalName(fileName);

  if (identifier.find('.') == std::string::npos)
    identifier = prefix + identifier;

  if (identifier.find('.') == std::string::npos && uuid.size() == 16)
    identifier += "-" + util::toHex(util::toBytes("UUID")) + util::toHex(uuid);

  return identifier;
}

} // namespace sign
