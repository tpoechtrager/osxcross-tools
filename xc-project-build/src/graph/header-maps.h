/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


#ifndef OSXCROSS_XC_PROJECT_BUILD_GRAPH_HEADER_MAPS_H
#define OSXCROSS_XC_PROJECT_BUILD_GRAPH_HEADER_MAPS_H

// The header maps that Xcode writes for a target T with the product name
// P, and what they contain, as measured with Xcode 26.6:
//
//   T-own-target-headers.hmap     the headers of T's Headers phase: a
//                                 public or private one as "h.h" ->
//                                 "P/h.h", a project header as "h.h" and
//                                 "P/h.h" -> its path
//   T-project-headers.hmap        every header of the project, in the order
//                                 of its groups: public and private ones
//                                 of a target as "h.h" -> "Q/h.h" (Q: that
//                                 target's product name), others as "h.h"
//                                 -> their path
//   T-all-target-headers.hmap     the public and private headers of all
//                                 targets as "Q/h.h" -> their path, those
//                                 of T and its dependencies last
//   T-all-non-framework-target-headers.hmap
//                                 the same without framework targets
//   T-generated-files.hmap, T.hmap
//                                 empty
//
// The compiler gets -iquote generated-files, -I own-target-headers,
// -I all-target-headers and -iquote project-headers.

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "common/base/hmap/hmap.h"
#include "project/project.h"

namespace graph {

struct HeaderMap {
  std::string name; // "T-own-target-headers.hmap"
  std::vector<hmap::Entry> entries;
};

// What the header maps and the overlay of the product headers need to
// know of each target of the project.
struct TargetProduct {
  TargetProduct()
      : framework(false), definesModule(false), foreign(false) {}

  std::string productName; // PRODUCT_NAME
  bool framework;          // a framework product type
  bool definesModule;      // DEFINES_MODULE = YES
  // The headers and the module map in the product of a framework, as
  // pairs of the path in the product and the file it comes from.
  std::vector<std::pair<std::string, std::string>> productHeaders;
  // TARGET_BUILD_DIR/FULL_PRODUCT_NAME, and the file reference of the
  // product.
  std::string productPath;
  std::string reference;
  // The product of a target of another project, which a reference proxy of
  // this project names.
  bool foreign;
  // Of a product of another project: the binary, which is linked by path.
  std::string executablePath;
};

// True for a header file by its file type or extension.
bool isHeader(const project::FileReference &ref);

// The six header maps of a target, in the order of the list above.
// products has an entry for each target ID of the project; paths of files
// relative to SOURCE_ROOT become absolute with the project's source root.
std::vector<HeaderMap>
makeHeaderMaps(const project::Project &project,
               const project::Target &target,
               const std::map<std::string, TargetProduct> &products);

} // namespace graph

#endif // OSXCROSS_XC_PROJECT_BUILD_GRAPH_HEADER_MAPS_H
