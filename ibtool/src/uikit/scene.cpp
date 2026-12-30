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

#include "uikit/scene.h"

#include <string>
#include <vector>

#include "document/reader.h"
#include "storyboard/scene.h"

namespace uikit {

namespace {

void expect(document::Reader &reader, const char *attribute,
            const char *only) {
  if (reader.text(attribute, "") != only)
    reader.refuse(attribute);
}

void readFirstResponder(const document::Node &node,
                        document::Problems &problems) {
  document::Reader reader(node, problems);
  expect(reader, "placeholderIdentifier", "IBFirstResponder");
  expect(reader, "sceneMemberID", "firstResponder");
  if (reader.has("customClass"))
    expect(reader, "customClass", "UIResponder");
  reader.requireID();
}

// The top and the bottom layout guide, which only a document without safe
// areas has.
void readLayoutGuides(document::Reader &controller,
                      const document::Head &head,
                      document::Problems &problems) {
  const document::Node *list = controller.child("layoutGuides", "");
  if (head.safeAreas == (list != nullptr)) {
    controller.refuseElement("needs layout guides if and only if the "
                             "document does not use safe areas");
    return;
  }
  if (!list)
    return;
  document::Reader all(*list, problems);
  const std::vector<const document::Node *> &guides = list->getChildren();
  const char *const types[] = {"top", "bottom"};
  if (guides.size() != 2 ||
      guides[0]->getName() != "viewControllerLayoutGuide" ||
      guides[1]->getName() != "viewControllerLayoutGuide") {
    all.refuseElement("has to have the top and the bottom guide");
    return;
  }
  for (size_t i = 0; i < 2; ++i) {
    document::Reader guide(*guides[i], problems);
    expect(guide, "type", types[i]);
    guide.requireID();
  }
}

void readController(const document::Node &node, const document::Head &head,
                    document::Problems &problems, Scene &scene) {
  document::Reader reader(node, problems);
  expect(reader, "sceneMemberID", "viewController");
  if (node.getID().empty())
    reader.refuseElement("without an id is not supported");
  readLayoutGuides(reader, head, problems);
  scene.view = reader.child("view", "view");
  if (!scene.view || scene.view->getID().empty())
    reader.refuseElement("without a view with an id is not supported");
}

} // unnamed namespace

bool readScene(const document::Document &document, const document::Head &head,
               document::Problems &problems, Scene &scene) {
  std::vector<storyboard::Scene> scenes;
  if (!storyboard::readScenes(document, problems, scenes))
    return false;
  if (scenes.size() != 1) {
    problems.add("Only storyboards with one scene are supported.");
    return false;
  }

  const document::Node *responder = nullptr;
  for (const document::Node *object : scenes[0].objects) {
    if (object->getName() == "viewController" && !scene.controller) {
      scene.controller = object;
      readController(*object, head, problems, scene);
    } else if (object->getName() == "placeholder" && !responder) {
      responder = object;
      readFirstResponder(*object, problems);
    } else {
      document::Reader reader(*object, problems);
      reader.refuseElement("is not supported in this scene");
    }
  }
  if (!scene.controller || !responder) {
    problems.add("Only storyboards whose scene has a view controller and a "
                 "First Responder are supported.");
    return false;
  }

  document::Reader root(document.getRoot(), problems);
  if (root.reference("initialViewController") != scene.controller)
    problems.add("The view controller has to be the initial one.");
  return problems.empty() && scene.view != nullptr;
}

plist::Value makeStoryboardInfo(const std::string &controllerNib) {
  plist::Value nibs = plist::makeDict();
  nibs.set(controllerNib, plist::makeString(controllerNib));
  plist::Value info = plist::makeDict();
  info.set("UIStoryboardDesignatedEntryPointIdentifier",
           plist::makeString(controllerNib));
  info.set("UIViewControllerIdentifiersToNibNames", nibs);
  info.set("UIStoryboardVersion", plist::makeInteger(1));
  return info;
}

} // namespace uikit
