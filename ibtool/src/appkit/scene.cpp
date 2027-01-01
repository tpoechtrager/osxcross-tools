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

#include "appkit/scene.h"

#include "document/reader.h"

namespace appkit {

// Connections to it have no target.
void readFirstResponder(const document::Node &node,
                        document::Problems &problems) {
  document::Reader reader(node, problems);
  if (reader.text("customClass", "") != "NSResponder")
    reader.refuse("customClass");
  if (reader.text("sceneMemberID", "") != "firstResponder")
    reader.refuse("sceneMemberID");
}

namespace {

bool isFirstResponder(const document::Node &node,
                      document::Problems &problems) {
  document::Reader reader(node, problems);
  return reader.has("sceneMemberID");
}

void readObjects(const std::vector<const document::Node *> &objects,
                 document::Problems &problems, Scene &scene) {
  for (const document::Node *child : objects) {
    if (child->getName() == "application") {
      if (!scene.objects.empty())
        problems.add(*child, "<application> has to be the first object.");
      scene.application = child;
      scene.objects.push_back(child);
    } else if (child->getName() == "customObject" &&
               isFirstResponder(*child, problems)) {
      if (scene.firstResponder)
        problems.add(*child, "The scene has two First Responders.");
      scene.firstResponder = child;
      readFirstResponder(*child, problems);
    } else if (child->getName() == "customObject" ||
               child->getName() == "menu") {
      // Menus of the scene, such as those of status items.
      scene.objects.push_back(child);
    } else {
      document::Reader reader(*child, problems);
      reader.refuseElement("is not supported in a scene");
    }
  }
}

} // unnamed namespace

bool readScene(const storyboard::Scene &from, document::Problems &problems,
               Scene &scene) {
  readObjects(from.objects, problems, scene);
  if (!scene.application || !scene.firstResponder) {
    problems.add("Only storyboards whose scene has an application and a "
                 "First Responder are supported.");
    return false;
  }
  return true;
}

} // namespace appkit
