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

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_COMPONENT_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_COMPONENT_H

// A component package in the making: one that is packed now or one that
// exists. It is a package of its own or a directory of a product archive.

#include <cstdint>

#include "common/base/xml/element.h"
#include "common/formats/archive/xar-writer.h"
#include "common/formats/package/package-info.h"

namespace package {

class Component {
public:
  virtual ~Component() {}

  virtual const PackageInfo &getInfo() const = 0;

  // Adds the members to 'writer' and their <file> elements to 'parent', the
  // <toc> or the element of a directory. The elements get the numbers from
  // 'nextId' on. The object must stay until the writer has written the
  // members.
  virtual void addTo(archive::XarWriter &writer, xml::Element &parent,
                     uint64_t &nextId) const = 0;
};

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_COMPONENT_H
