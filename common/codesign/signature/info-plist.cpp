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

#include "common/codesign/signature/info-plist.h"

#include <string>

namespace signature {

bool parseInfoPlistSection(const util::Bytes &section, plist::Value &value) {
  const std::string text = util::toString(section);

  if (plist::parse(text, value))
    return true;

  const std::string end = "</plist>";
  const size_t pos = text.find(end);
  return pos != std::string::npos &&
         plist::parse(text.substr(0, pos + end.size()), value);
}

} // namespace signature
