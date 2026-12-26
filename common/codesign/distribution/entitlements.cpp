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

#include "common/codesign/distribution/entitlements.h"

#include <algorithm>

#include "common/base/util/text.h"

namespace distribution {

bool checkEntitlementsFormat(const util::Bytes &xml, std::string &problem) {
  const std::string text = util::toString(xml);
  const std::string end = "</plist>";

  if (util::startsWith(text, "bplist")) {
    problem = "a binary property list";
    return false;
  }

  if (util::startsWith(text, "\xef\xbb\xbf")) {
    problem = "a byte order mark at the start";
    return false;
  }

  const auto other = std::find_if(xml.begin(), xml.end(),
                                  [](uint8_t byte) { return byte >= 0x80; });

  if (other != xml.end()) {
    problem = "a character that is not ASCII at byte " +
              std::to_string(other - xml.begin());
    return false;
  }

  const size_t position = text.rfind(end);

  if (text.find("<plist") == std::string::npos ||
      position == std::string::npos) {
    problem = "an incomplete XML property list";
    return false;
  }

  if (text.find_first_not_of(" \t\r\n", position + end.size()) !=
      std::string::npos) {
    problem = "characters after the end of the property list";
    return false;
  }

  plist::Value value;

  if (!plist::parse(text, value) || !value.isDict()) {
    problem = "an XML property list that cannot be read";
    return false;
  }

  return true;
}

bool isEntitlementSet(const plist::Value &entitlements, const char *name) {
  const plist::Value &value = entitlements[name];

  switch (value.type) {
  case plist::Value::BOOLEAN:
    return value.boolean;
  case plist::Value::INTEGER:
    return value.string != "0";
  case plist::Value::STRING: {
    const std::string text = util::asciiLower(value.string);
    return text == "true" || text == "yes" || text == "1";
  }
  default:
    return false;
  }
}

} // namespace distribution
