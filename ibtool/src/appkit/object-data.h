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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_APPKIT_OBJECT_DATA_H
#define OSXCROSS_IBTOOL_APPKIT_OBJECT_DATA_H

// The root object of a NIB of macOS with its NSIBObjectData.

#include <vector>

#include "nib/builder.h"

namespace appkit {

struct ObjectData {
  ObjectData() : owner(nullptr) {}

  resources::Object *owner; // the File's Owner
  // All other objects with their parents, in the order of the archive.
  std::vector<resources::Object *> objects;
  std::vector<resources::Object *> parents;
  // Connectors without a number, in the archive before the others.
  std::vector<resources::Object *> early;
  std::vector<resources::Object *> connectors;
  std::vector<resources::Object *> visibleWindows;
  // The empty NSArray that objects of the document have too, or null.
  resources::Object *emptyArray = nullptr;
};

resources::Object *makeRoot(resources::Graph &graph, const ObjectData &data);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_OBJECT_DATA_H
