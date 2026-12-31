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

#include <functional>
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
  // How many of the connectors, at their end, are bindings.
  size_t bindings = 0;
  // In a list of their own, numbered before the bindings.
  std::vector<resources::Object *> accessibility;
  std::vector<resources::Object *> visibleWindows;
  // The empty NSArray that objects of the document have too, or null.
  resources::Object *emptyArray = nullptr;
};

resources::Object *makeRoot(resources::Graph &graph, const ObjectData &data);

// Appends the object of 'node' and its parent.
void addObject(const document::Node &node, nib::Builder &builder,
               ObjectData &data);

// An object that stands for one outside of the NIB.
resources::Object *makeStandIn(nib::Builder &builder, const char *className);

// Writes the NIB of 'builder', whose objects are compiled: connects them, lets
// 'collect' give the owner and the objects in the order of the archive, and
// encodes it. 'firstResponder' is as for makeConnectors(). False with a
// problem or without an owner.
bool writeNib(nib::Builder &builder, const document::Node *firstResponder,
              const std::function<void(ObjectData &)> &collect,
              util::Bytes &bytes);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_OBJECT_DATA_H
