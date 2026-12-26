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

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_DISTRIBUTION_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_DISTRIBUTION_H

// The Distribution of a product, as productbuild writes a new one.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/xml/element.h"
#include "common/formats/package/package-info.h"
#include "common/formats/package/requirements.h"

namespace package {

// One component package of a product, with its choice.
struct DistributionPackage {
  DistributionPackage() : hasContents(false), installKBytes(0) {}

  std::string identifier;
  std::string version;
  std::string file;     // the name of the package, "a.pkg"
  std::string location; // customLocation of the choice; empty: none
  std::string title;    // of the choice; empty: none
  // For a product archive, which holds the package and says what is in it.
  bool hasContents;
  uint64_t installKBytes;
  std::vector<BundleRecord> bundles;
};

struct DistributionSettings {
  DistributionSettings() : fromComponent(false) {}

  std::vector<DistributionPackage> packages;
  std::string ui;             // empty: none
  // A product that is made from a component has its <product> first, and
  // the title and version of that component.
  bool fromComponent;
  std::string title;            // empty: none
  std::string componentVersion; // empty: none
  std::string productId;      // empty: none
  std::string productVersion; // empty: none
  std::vector<std::string> architectures; // of the components
  Requirements requirements;
  OsRanges os;
};

// Writes the document. Packages with an identifier that another one before
// has get "-1", "-2" and so on appended to their ids; those identifiers are
// added to 'duplicates'.
bool writeDistribution(const DistributionSettings &settings,
                       std::string &document,
                       std::vector<std::string> &duplicates,
                       std::string &error);

// The <bundle-version> of a pkg-ref: the bundles of its package.
xml::Element makeBundleVersion(const std::vector<BundleRecord> &bundles);

// The name in a URL or a reference, percent encoded.
std::string encodeReference(const std::string &name);

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_DISTRIBUTION_H
