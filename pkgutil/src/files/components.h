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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/


#ifndef PKGUTIL_FILES_COMPONENTS_H
#define PKGUTIL_FILES_COMPONENTS_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/formats/package/output.h"
#include "common/formats/package/tree.h"

namespace files {

// A member of a component that --flatten-full makes anew.
struct ComponentMember {
  size_t component; // the tree index of the directory of the component
  size_t index;     // of the entry that it replaces, or package::NoParent
  std::string name;
  // The bytes, or else 'staged'.
  std::shared_ptr<const std::vector<uint8_t> > bytes;
  std::shared_ptr<const package::StagedFile> staged;
};

struct ComponentPlan {
  std::vector<ComponentMember> members;
  std::vector<size_t> leftOut; // entries that are not in the package
  std::vector<std::string> warnings;
};

// What "pkgutil --flatten-full" does with the components in 'tree', a
// directory as --expand-full writes it: the top directory if it has a
// PackageInfo, else each directory whose name ends with ".pkg". The Payload
// directory of a component becomes a payload again, in the compression that
// --expand-full recorded in an attribute of the component directory, and the
// Bom and the file counts of the PackageInfo are made from it. A component
// without a Payload directory keeps its PackageInfo and gets no Bom. Of a
// component, only PackageInfo, the payload, Bom and Scripts go into the
// package, as with Apple's tool. Payloads are packed into temporary files in
// 'stagingDirectory', which exist as long as 'plan' does; 'block' must outlive
// it. The owners of the files of this user become 0:0.
bool planComponents(const package::Tree &tree, int64_t time,
                    const std::string &stagingDirectory,
                    const platform::SignalBlock &block, ComponentPlan &plan,
                    std::string &error);

} // namespace files

#endif // PKGUTIL_FILES_COMPONENTS_H
