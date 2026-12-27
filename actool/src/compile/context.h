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

#ifndef OSXCROSS_ACTOOL_COMPILE_CONTEXT_H
#define OSXCROSS_ACTOOL_COMPILE_CONTEXT_H

// What the parts of the compiler share.

#include <string>

#include "common/formats/image/car.h"
#include "common/formats/resources/asset-catalog.h"
#include "program/options.h"
#include "report/report.h"

namespace compile {

struct Context {
  const program::Options &options;
  report::Report &report;
  const std::vector<std::string> &catalogs; // absolute paths
  image::CarProfile profile;

  bool isMac() const { return profile == image::CAR_MACOS; }
  bool hasDevice(const char *device) const;

  // "./A.imageset" of a set, with 'suffix' after it.
  static std::string getItem(const resources::CatalogSet &set,
                             const std::string &suffix = std::string());

  // A warning about a set, printed with --warnings.
  void warn(const resources::CatalogSet &set, const std::string &text,
            const char *type, const std::string &suffix = std::string());

  // Content that is not handled. It is an error, or with --skip-unsupported a
  // notice, which is always printed; the caller leaves the content out. 'text'
  // names the set, the file or key and the value.
  void unsupported(const resources::CatalogSet &set, const std::string &text);
};

} // namespace compile

#endif // OSXCROSS_ACTOOL_COMPILE_CONTEXT_H
