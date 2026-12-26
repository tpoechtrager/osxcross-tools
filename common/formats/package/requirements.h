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

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_REQUIREMENTS_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_REQUIREMENTS_H

// The requirements of a product (productbuild --product): the property list,
// and the ranges of macOS versions that they allow.

#include <string>
#include <vector>

#include "common/formats/package/package-info.h"

namespace package {

struct RequiredBundle {
  RequiredBundle() : search(false) {}

  std::string id;
  PlistString path, shortVersion, version;
  bool search;
};

struct Requirements {
  Requirements()
      : home(false), allBundles(true), singleGraphicsDevice(false) {}

  std::vector<std::string> os;
  std::vector<std::string> architectures; // empty: the default
  std::string ram;                        // in GB with two decimals
  bool home;
  std::vector<RequiredBundle> bundles;
  bool allBundles;
  // Predicates, formatted; empty: none.
  std::string glRenderer, clDevice, metalDevice, sysctl;
  bool singleGraphicsDevice;
};

enum RequirementsResult {
  REQUIREMENTS_OK,
  REQUIREMENTS_NOT_VALID, // no property list with a dictionary
  REQUIREMENTS_BAD_VALUE  // 'error' says which
};

RequirementsResult readRequirements(const std::string &data,
                                    Requirements &requirements,
                                    std::string &error);

struct OsRange {
  std::string min;
  std::string before; // empty: all from 'min' on
};

struct OsRanges {
  OsRanges() : fromFloorsOnly(false) {}

  std::vector<OsRange> ranges; // the highest first
  std::vector<std::string> ignored; // values without a minor version
  // Nothing asks for a volume check but the graphics requirements.
  bool fromFloorsOnly;
};

// The ranges that 'requirements' allow, together with the minimum of the
// first component and the highest minimum of the packages (empty: none).
// Graphics requirements and the packages raise lower values, and
// sysctl-requirements drops those below 10.10.
OsRanges makeOsRanges(const Requirements &requirements,
                      const std::string &componentMinimum,
                      const std::string &packageMinimum);

// Whether version 'a' is lower than 'b'; missing components count as 0.
bool isLowerVersion(const std::string &a, const std::string &b);

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_REQUIREMENTS_H
