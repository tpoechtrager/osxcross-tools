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

#include "common/base/plist/plist.h"

namespace sign {

namespace {

bool isDigit(char c) { return isdigit(static_cast<unsigned char>(c)) != 0; }

} // unnamed namespace

std::string getCanonicalName(const std::string &fileName) {
  std::string name = fileName;
  const size_t dot = name.rfind('.');

  if (dot != std::string::npos && dot + 1 < name.size() &&
      !isDigit(name[dot + 1]))
    name.erase(dot);

  if (name.empty() || isDigit(name[0]) || name[0] == '.')
    return name;

  // Of the digits and dots at the end, the first number stays, with the
  // dot before it.
  size_t end = name.size();

  while (isDigit(name[end - 1]) || name[end - 1] == '.')
    --end;

  if (end < name.size() && name[end] == '.')
    ++end;

  while (end < name.size() && isDigit(name[end]))
    ++end;

  return name.substr(0, end);
}

bool parseInfoPlistSection(const util::Bytes &section, plist::Value &value) {
  const std::string text = util::toString(section);

  if (plist::parse(text, value))
    return true;

  const std::string end = "</plist>";
  const size_t pos = text.find(end);
  return pos != std::string::npos &&
         plist::parse(text.substr(0, pos + end.size()), value);
}

std::string deriveIdentifier(const std::string &fileName,
                             const std::string &prefix,
                             const util::Bytes &infoPlist,
                             const util::Bytes &identification) {
  plist::Value info;

  if (!infoPlist.empty() && parseInfoPlistSection(infoPlist, info) &&
      info["CFBundleIdentifier"].isString() &&
      !info["CFBundleIdentifier"].string.empty()) {
    // --prefix applies to it, too, but an ad-hoc signature does not add
    // the identification to it.
    const std::string &declared = info["CFBundleIdentifier"].string;
    return declared.find('.') == std::string::npos ? prefix + declared
                                                   : declared;
  }

  std::string identifier = getCanonicalName(fileName);

  if (identifier.find('.') == std::string::npos)
    identifier = prefix + identifier;

  if (identifier.find('.') == std::string::npos && !identification.empty())
    identifier += "-" + util::toHex(identification);

  return identifier;
}

std::string deriveBundleIdentifier(const std::string &bundleName,
                                   const std::string &prefix,
                                   const util::Bytes &infoPlist,
                                   const util::Bytes &identification) {
  plist::Value info;

  if (!infoPlist.empty() && parseInfoPlistSection(infoPlist, info) &&
      info["CFBundleIdentifier"].type == plist::Value::NONE &&
      info["CFBundleName"].isString() &&
      !info["CFBundleName"].string.empty()) {
    const std::string &name = info["CFBundleName"].string;
    return name.find('.') == std::string::npos ? prefix + name : name;
  }

  return deriveIdentifier(bundleName, prefix, infoPlist, identification);
}

} // namespace sign
