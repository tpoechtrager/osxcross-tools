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

#include "storyboard/scene.h"

#include "document/reader.h"

namespace storyboard {

bool readScenes(const document::Document &document,
                document::Problems &problems, std::vector<Scene> &scenes) {
  document::Reader root(document.getRoot(), problems);
  const document::Node *list = root.child("scenes", "");
  if (!list) {
    problems.add("The storyboard has no scenes.");
    return false;
  }

  document::Reader reader(*list, problems);
  for (const document::Node *child : list->getChildren()) {
    if (child->getName() != "scene")
      continue;
    Scene scene{child, {}};
    document::Reader entry(*child, problems);
    if (const document::Node *objects = entry.child("objects", "")) {
      document::Reader all(*objects, problems);
      scene.objects = objects->getChildren();
    }
    scenes.push_back(scene);
  }
  return true;
}

} // namespace storyboard
