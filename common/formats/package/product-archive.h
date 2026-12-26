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

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_PRODUCT_ARCHIVE_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_PRODUCT_ARCHIVE_H

// A product archive: the Distribution and a directory "name.pkg" with the
// members of each component.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/xml/element.h"
#include "common/formats/archive/xar-writer.h"
#include "common/formats/package/component.h"

namespace package {

struct ProductComponent {
  std::string name; // of the directory, "a.pkg"
  const Component *component;
};

// Adds the Distribution and the directories of the components, in their
// order, to 'writer' and their <file> elements to 'toc', which lists them as
// productbuild does: the Distribution first, the components from the last to
// the first one. Fails for two components with one name.
bool addProduct(archive::XarWriter &writer, xml::Element &toc,
                const std::string &distribution,
                const std::vector<ProductComponent> &components,
                std::string &error);

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_PRODUCT_ARCHIVE_H
