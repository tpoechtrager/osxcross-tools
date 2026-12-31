/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_UIKIT_SIZE_CLASSES_H
#define OSXCROSS_IBTOOL_UIKIT_SIZE_CLASSES_H

// What the variations of a document say about size classes: the trait storages
// of a NIB.

#include <vector>

#include "nib/builder.h"

namespace uikit {

// Reads the variations of 'node' and of the elements below that can have them
// into their notes, and notes the constraints and subviews that are not
// installed: those that the mask for "default" excludes, and constraints about
// such views. Has to run before the elements are compiled. In a storyboard
// every variation is refused.
void readSizeClasses(const document::Node &node, bool storyboard,
                     nib::Builder &builder);

// Whether 'node' is a constraint or view that is not installed.
bool isUninstalled(const document::Node &node, const nib::Builder &builder);

// The 'objects' of the elements in the list 'list' of 'owner', such as
// "subviews", without those that are not installed.
std::vector<resources::Object *>
getInstalled(const std::vector<resources::Object *> &objects,
             const document::Node &owner, const char *list,
             const nib::Builder &builder);

// Appends to 'lists' the trait storages of each of 'roots' that has some. Runs
// after all elements are compiled.
void addSizeClasses(const std::vector<const document::Node *> &roots,
                    nib::Builder &builder, resources::Object &lists);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_SIZE_CLASSES_H
