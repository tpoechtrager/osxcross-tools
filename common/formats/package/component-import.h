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

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_COMPONENT_IMPORT_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_COMPONENT_IMPORT_H

// An existing component package that goes into a product archive: its members
// are checked and copied as they are. Nothing of it is run.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/xml/element.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/archive/xar-writer.h"
#include "common/formats/archive/xar.h"
#include "common/formats/package/component.h"
#include "common/formats/package/package-info.h"

namespace package {

// The PackageInfo of the component package at 'path'.
bool readComponentPackageInfo(const std::string &path, PackageInfo &info,
                              std::string &error);

enum ImportResult {
  IMPORT_OK,
  IMPORT_PRODUCT_ARCHIVE, // the package is one; 'error' is empty
  IMPORT_FAILED           // 'error' has the reason
};

class ImportedComponent : public Component {
public:
  ImportedComponent() : heapStart(0) {}

  // Reads the package and checks it: one PackageInfo with an identifier, Bom
  // and Payload if it names a payload, no member twice, no name that leads
  // elsewhere, hard links that have their data, and data that is inside the
  // heap, does not overlap and matches its sizes and checksums. The
  // signature of the package is not kept.
  ImportResult open(const std::string &path, std::string &error);

  const PackageInfo &getInfo() const override { return info; }

  // The device and file number of the package that was opened.
  bool getIdentity(uint64_t &device, uint64_t &file) const {
    return source.getIdentity(device, file);
  }

  void addTo(archive::XarWriter &writer, xml::Element &parent,
             uint64_t &nextId) const override;

private:
  bool checkMembers(std::string &error) const;

  archive::FileSource source;
  archive::XarReader reader;
  xml::Element files; // <toc> with only the <file> elements
  PackageInfo info;
  uint64_t heapStart;
};

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_COMPONENT_IMPORT_H
