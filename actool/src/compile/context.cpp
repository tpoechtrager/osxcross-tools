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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#include "compile/context.h"

#include <algorithm>

#include "common/base/util/text.h"

namespace compile {

bool Context::hasDevice(const char *device) const {
  return std::find(options.devices.begin(), options.devices.end(), device) !=
         options.devices.end();
}

std::string Context::getItem(const resources::CatalogSet &set,
                             const std::string &suffix) {
  return "./" + util::escape(set.path) + suffix;
}

void Context::warn(const resources::CatalogSet &set, const std::string &text,
                   const char *type, const std::string &suffix) {
  report.add({report::DOCUMENT_WARNINGS, catalogs[set.catalog],
              getItem(set, suffix), text, type, ""});
}

void Context::unsupported(const resources::CatalogSet &set,
                          const std::string &text) {
  const std::string &catalog = catalogs[set.catalog];
  if (options.skipUnsupported) {
    report.notice(catalog, "Left out: " + text);
  } else {
    report.add({report::ERRORS, catalog, getItem(set), text, "", ""});
  }
}

} // namespace compile
