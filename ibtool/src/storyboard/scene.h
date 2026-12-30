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

#ifndef OSXCROSS_IBTOOL_STORYBOARD_SCENE_H
#define OSXCROSS_IBTOOL_STORYBOARD_SCENE_H

// The scenes of a storyboard and their objects. What a scene may have is up
// to the platform.

#include <vector>

#include "document/document.h"
#include "document/problems.h"

namespace storyboard {

struct Scene {
  const document::Node *node;
  // The children of <objects>, in the order of the document. They count as
  // read only when somebody reads them.
  std::vector<const document::Node *> objects;
};

// False without <scenes>.
bool readScenes(const document::Document &document,
                document::Problems &problems, std::vector<Scene> &scenes);

} // namespace storyboard

#endif // OSXCROSS_IBTOOL_STORYBOARD_SCENE_H
