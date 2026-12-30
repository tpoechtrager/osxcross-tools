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

namespace {

// The First Responder is not archived; connections to it have no target.
void readFirstResponder(const document::Node &node,
                        document::Problems &problems) {
  document::Reader reader(node, problems);
  if (reader.text("customClass", "") != "NSResponder")
    reader.refuse("customClass");
  if (reader.text("sceneMemberID", "") != "firstResponder")
    reader.refuse("sceneMemberID");
}

bool isFirstResponder(const document::Node &node,
                      document::Problems &problems) {
  document::Reader reader(node, problems);
  return reader.has("sceneMemberID");
}

void readObjects(const document::Node &node, document::Problems &problems,
                 Scene &scene) {
  document::Reader objects(node, problems);
  for (const document::Node *child : node.getChildren()) {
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

bool readScene(const document::Document &document,
               document::Problems &problems, Scene &scene) {
  document::Reader root(document.getRoot(), problems);
  const document::Node *scenes = root.child("scenes", "");
  if (!scenes) {
    problems.add("The storyboard has no scenes.");
    return false;
  }

  document::Reader list(*scenes, problems);
  size_t count = 0;
  for (const document::Node *child : scenes->getChildren()) {
    if (child->getName() != "scene")
      continue;
    if (++count > 1) {
      problems.add(*child, "Only storyboards with one scene, that of the "
                           "application, are supported.");
      return false;
    }
    document::Reader reader(*child, problems);
    if (const document::Node *objects = reader.child("objects", ""))
      readObjects(*objects, problems, scene);
  }

  if (!scene.application || !scene.firstResponder) {
    problems.add("Only storyboards whose scene has an application and a "
                 "First Responder are supported.");
    return false;
  }
  return true;
}

plist::Value makeInfo() {
  plist::Value nibs = plist::makeDict();
  nibs.set(MainMenuName, plist::makeString(MainMenuName));
  plist::Value info = plist::makeDict();
  info.set("NSStoryboardMainMenu", plist::makeString(MainMenuName));
  info.set("NSViewControllerIdentifiersToNibNames", nibs);
  info.set("NSStoryboardVersion", plist::makeInteger(1));
  return info;
}

} // namespace storyboard
