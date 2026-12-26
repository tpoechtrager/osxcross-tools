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

// A product archive: the Distribution, a directory "name.pkg" with the
// members of each component, and the Resources and Scripts of the product.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/xml/element.h"
#include "common/formats/archive/xar-writer.h"
#include "common/formats/package/component.h"
#include "common/formats/package/resources.h"

namespace package {

struct ProductComponent {
  std::string name; // of the directory, "a.pkg"
  const Component *component;
};

// What a product has besides its Distribution and components.
struct ProductFiles {
  std::vector<Resource> resources; // as findResources() gives them
  std::vector<uint8_t> scripts;    // of packScripts(); empty: none
};

// Adds the Distribution, the directories of the components in their order,
// and the files to 'writer' and their <file> elements to 'toc', which lists
// them as productbuild does: the Distribution first, the components from the
// last to the first one. Fails for two components with one name.
bool addProduct(archive::XarWriter &writer, xml::Element &toc,
                const std::string &distribution,
                const std::vector<ProductComponent> &components,
                const ProductFiles &files, std::string &error);

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_PRODUCT_ARCHIVE_H
