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

#ifndef OSXCROSS_IBTOOL_APPKIT_COMPILE_H
#define OSXCROSS_IBTOOL_APPKIT_COMPILE_H

// Compiles a macOS document for one system.

#include <map>
#include <vector>

#include "appkit/constraints.h"
#include "appkit/object-data.h"
#include "appkit/scene.h"
#include "document/document.h"
#include "document/problems.h"
#include "nib/result.h"
#include "target/target.h"

namespace appkit {

// Reads the document anew (Document::beginPass()). The caller reports what was
// not read.
bool compile(const document::Document &document, const target::Target &target,
             nib::Result &result, document::Problems &problems);

// The frames of the views at 'node' and below.
void readFrames(const document::Node &node, nib::Frames &frames,
                document::Problems &problems);

// The objects of 'node' and below in the order of the document, each with its
// constraints after everything inside of it.
void addXibTree(const document::Node &node, const ViewConstraints &constraints,
                nib::Builder &builder, ObjectData &data);

// The NIB with the application and the main menu of a storyboard.
bool compileMainMenu(const nib::Pass &pass, const Scene &scene,
                     util::Bytes &bytes);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_COMPILE_H
