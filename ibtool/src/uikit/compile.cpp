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

#include "uikit/compile.h"

#include <string>
#include <utility>
#include <vector>

#include "common/formats/resources/nib-encoder.h"
#include "document/head.h"
#include "nib/builder.h"
#include "nib/class-rules.h"
#include "uikit/archives.h"
#include "uikit/cells.h"
#include "uikit/controllers.h"
#include "uikit/elements.h"
#include "uikit/layout.h"
#include "uikit/storyboard.h"

namespace uikit {

namespace {

void readFirstResponder(const document::Node &node,
                        document::Problems &problems) {
  document::Reader reader(node, problems);
  reader.expect("placeholderIdentifier", "IBFirstResponder");
  reader.expect("sceneMemberID", "firstResponder");
  if (reader.has("customClass"))
    reader.expect("customClass", "UIResponder");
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
    guide.expect("type", types[i]);
    guide.requireID();
  }
}

void readController(const document::Node &node, const document::Head &head,
                    document::Problems &problems) {
  document::Reader reader(node, problems);
  reader.expect("sceneMemberID", "viewController");
  if (node.getID().empty())
    reader.refuseElement("without an id is not supported");
  readLayoutGuides(reader, head, problems);
  const document::Node *view = reader.child("view", "view");
  if (!view || view->getID().empty())
    reader.refuseElement("without a view with an id is not supported");
}

// What can be compiled of a storyboard is a launch screen: one scene with the
// initial view controller, its view and the First Responder.
bool checkLaunchScene(const Storyboard &storyboard,
                      const document::Document &document,
                      const document::Head &head,
                      document::Problems &problems) {
  if (storyboard.scenes.size() != 1) {
    problems.add("Only storyboards with one scene are supported.");
    return false;
  }
  const Scene &scene = storyboard.scenes[0];
  const Controller *controller = nullptr;
  if (scene.controller != NoController)
    controller = &storyboard.controllers[scene.controller];
  if (controller && controller->node->getName() == "viewController")
    readController(*controller->node, head, problems);
  else if (controller)
    document::Reader(*controller->node, problems)
        .refuseElement("is not supported in this scene");
  if (scene.firstResponder)
    readFirstResponder(*scene.firstResponder, problems);
  for (const auto *objects : {&scene.exits, &scene.others})
    for (const document::Node *object : *objects)
      document::Reader(*object, problems)
          .refuseElement("is not supported in this scene");
  if (!controller || controller->node->getName() != "viewController" ||
      !scene.firstResponder) {
    problems.add("Only storyboards whose scene has a view controller and a "
                 "First Responder are supported.");
    return false;
  }

  document::Reader root(document.getRoot(), problems);
  if (root.reference("initialViewController") != controller->node)
    problems.add("The view controller has to be the initial one.");
  return problems.empty() && controller->view &&
         storyboard.findArchive(Archive::CONTROLLER, scene.controller) &&
         storyboard.findArchive(Archive::VIEW, scene.controller);
}

// The frames of all views, which are those of the document.
void readFrames(const document::Node &node, document::Problems &problems,
                nib::Frames &frames) {
  const nib::Element *element =
      nib::findElement(Elements, ElementCount, node.getName());
  if (element && (element->roles & nib::IsView))
    frames.read(node, element->roles & nib::MayBeEmpty, problems);
  // Without a frame, Apple's ibtool makes a content view 1000 by 1000.
  if (isContentView(node) && !frames.find(node))
    frames.set(node, nib::Rect{0, 0, 1000, 1000});
  for (const document::Node *child : node.getChildren())
    readFrames(*child, problems, frames);
}

// The sizes that the editor got from designable views, which change nothing.
void readDesignables(document::Reader &root, document::Problems &problems) {
  const document::Node *list = root.child("designables", "");
  if (!list)
    return;
  document::Reader all(*list, problems);
  for (const document::Node *node : list->getChildren()) {
    if (node->getName() != "designable")
      continue;
    document::Reader designable(*node, problems);
    designable.text("name", "");
    if (const document::Node *size =
            designable.child("size", "intrinsicContentSize")) {
      document::Reader values(*size, problems);
      values.number("width", 0);
      values.number("height", 0);
    }
  }
}

// Apple's ibtool refuses custom classes, custom objects and runtime
// attributes anywhere in a launch screen.
void checkLaunchElements(const document::Node &node,
                         document::Problems &problems) {
  const std::string &name = node.getName();
  if (name == "customObject" || name == "userDefinedRuntimeAttributes")
    problems.add(node, "<" + name + "> is not supported in a launch screen.");
  // That of the First Responder names no class of the program.
  if (name != "placeholder")
    for (const auto &attribute : node.getAttributes())
      if (attribute.first == "customClass")
        problems.add(node,
                     "A custom class is not supported in a launch screen.");
  for (const document::Node *child : node.getChildren())
    checkLaunchElements(*child, problems);
}

// Beside the File's Owner and the First Responder, the XIB of a launch screen
// has one view at most. A view controller there is not supported anyway, and
// other kinds of views were not measured.
void checkLaunchObjects(const std::vector<const document::Node *> &objects,
                        document::Problems &problems) {
  size_t views = 0;
  for (const document::Node *object : objects) {
    if (object->getName() == "placeholder") {
      // Other proxies are refused there.
      for (const auto &attribute : object->getAttributes())
        if (attribute.first == "placeholderIdentifier" &&
            attribute.second != "IBFilesOwner" &&
            attribute.second != "IBFirstResponder")
          problems.add(*object, "A placeholder of another object is not "
                                "supported in a launch screen.");
    } else if (object->getName() != "view" || ++views > 1) {
      problems.add(*object, "A launch screen with anything else than one "
                            "view at the top is not supported.");
    }
  }
}

// The <objects> of a XIB.
bool readXib(const document::Document &document, document::Problems &problems,
             std::vector<const document::Node *> &objects) {
  document::Reader root(document.getRoot(), problems);
  // The device only decides what the editor shows.
  if (const document::Node *node = root.child("device", "")) {
    document::Reader device(*node, problems);
    for (const char *attribute : {"id", "orientation", "appearance"})
      device.text(attribute, "");
    readAdaptation(device, problems);
  }
  readDesignables(root, problems);
  const document::Node *list = root.child("objects", "");
  if (!list) {
    problems.add("The document has no objects.");
    return false;
  }
  document::Reader all(*list, problems);
  objects = list->getChildren();
  // Every XIB that was measured has one of each, though not always first.
  size_t owners = 0, responders = 0;
  for (const document::Node *object : objects)
    if (object->getName() == "placeholder")
      for (const auto &attribute : object->getAttributes())
        if (attribute.first == "placeholderIdentifier") {
          owners += attribute.second == "IBFilesOwner";
          responders += attribute.second == "IBFirstResponder";
        }
  if (owners != 1 || responders != 1)
    problems.add("Only documents with one File's Owner and one First "
                 "Responder are supported.");
  return true;
}

} // unnamed namespace

bool compile(const document::Document &document, const target::Target &target,
             nib::Result &result, document::Problems &problems) {
  result = nib::Result();

  resources::ClassRules rules;
  std::string error;
  if (!rules.parse(nib::UIKitClassRules, nib::UIKitClassRuleCount, error)) {
    problems.add("Internal error: " + error + ".");
    return false;
  }

  document::Head head;
  if (!document::readHead(document, problems, head))
    return false;
  if (!head.ios) {
    problems.add("This is not a document of iOS.");
    return false;
  }
  if (head.launchScreen)
    checkLaunchElements(document.getRoot(), problems);
  if (!head.storyboard) {
    std::vector<const document::Node *> objects;
    if (!readXib(document, problems, objects))
      return false;
    if (head.launchScreen)
      checkLaunchObjects(objects, problems);
    nib::Frames frames;
    for (const document::Node *object : objects) {
      readFrames(*object, problems, frames);
      const nib::Element *element =
          nib::findElement(Elements, ElementCount, object->getName());
      // A cell has its size at every target.
      if (element && (element->roles & nib::IsView) &&
          object->getName() != "tableViewCell" &&
          object->getName() != "collectionViewCell" &&
          object->getName() != "collectionReusableView")
        layOutTopView(document, target, *object, frames, problems);
    }
    const nib::Pass pass = {document,     head,
                            target,       rules,
                            resources::NIB_UIKIT,
                            Elements,     ElementCount,
                            problems,     frames};
    util::Bytes data;
    if (!makeXibNib(pass, objects, data))
      return false;
    result.nibs.push_back(nib::Nib{std::string(), std::move(data)});
    return true;
  }
  Storyboard storyboard;
  if (!readStoryboard(document, problems, storyboard) ||
      !checkLaunchScene(storyboard, document, head, problems))
    return false;
  const size_t only = storyboard.scenes[0].controller;
  const Archive &controllerArchive =
      *storyboard.findArchive(Archive::CONTROLLER, only);
  const Archive &viewArchive = *storyboard.findArchive(Archive::VIEW, only);

  nib::Frames frames;
  for (const document::Node *root : viewArchive.part.roots)
    readFrames(*root, problems, frames);
  sizeControllerView(document, target, *viewArchive.principal, problems,
                     frames);
  const nib::Pass pass = {document,     head,
                          target,       rules,
                          resources::NIB_UIKIT,
                          Elements,     ElementCount,
                          problems,     frames};
  util::Bytes controller, view;
  if (!makeViewNib(pass, viewArchive, view) ||
      !problems.empty() ||
      !makeControllerNib(pass, controllerArchive, controller))
    return false;

  result.nibs.push_back(
      nib::Nib{controllerArchive.name, std::move(controller)});
  result.nibs.push_back(nib::Nib{viewArchive.name, std::move(view)});
  result.info = storyboard.makeInfo();
  return true;
}

} // namespace uikit
