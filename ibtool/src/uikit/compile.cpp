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
#include "uikit/bar-items.h"
#include "uikit/cells.h"
#include "uikit/colors.h"
#include "uikit/connections.h"
#include "uikit/containers.h"
#include "uikit/controllers.h"
#include "uikit/elements.h"
#include "uikit/gestures.h"
#include "uikit/layout.h"
#include "uikit/other-controllers.h"
#include "uikit/segues.h"
#include "uikit/storyboard.h"

namespace uikit {

namespace {

// Where the unwind segues of the scene lead to.
void readExit(const document::Node &node, document::Problems &problems) {
  document::Reader reader(node, problems);
  reader.expect("sceneMemberID", "exit");
  reader.requireID();
}

void readFirstResponder(const document::Node &node,
                        document::Problems &problems) {
  document::Reader reader(node, problems);
  reader.expect("placeholderIdentifier", "IBFirstResponder");
  reader.expect("sceneMemberID", "firstResponder");
  if (reader.has("customClass"))
    reader.expect("customClass", "UIResponder");
  reader.requireID();
}

// An object beside a controller: a gesture recognizer without what would go
// into the NIB of the controller beside it.
void checkOther(const document::Node &node, document::Problems &problems) {
  bool supported = getRecognizerClass(node.getName()) &&
                   !document::findValue(node, "customClass");
  for (const document::Node *child : node.getChildren())
    if (child->getName() == "userDefinedRuntimeAttributes" ||
        child->getName() == "accessibility")
      supported = false;
  if (!supported)
    document::Reader(node, problems)
        .refuseElement("is not supported in this scene");
}

// A scene has a view controller with its view, or a controller whose view
// UIKit makes, with the First Responder, exits and gesture recognizers. Or it
// has a reference to a controller of another storyboard and the First
// Responder.
void checkScene(const Storyboard &storyboard, const Scene &scene,
                const document::Head &head, document::Problems &problems) {
  const Controller *controller = nullptr;
  if (scene.controller != NoController)
    controller = &storyboard.controllers[scene.controller];
  const std::string kind =
      controller ? controller->node->getName() : std::string();
  const bool reference = kind == "viewControllerPlaceholder";
  const bool supported =
      hasViewElement(kind) || isOtherController(kind) ||
      (controller && isContainer(*controller->node));
  if (supported)
    checkController(*controller->node, head, problems);
  else if (controller && !reference)
    document::Reader(*controller->node, problems)
        .refuseElement("is not supported in this scene");
  if (scene.firstResponder)
    readFirstResponder(*scene.firstResponder, problems);
  for (const document::Node *exit : scene.exits)
    if (reference)
      document::Reader(*exit, problems)
          .refuseElement("is not supported in this scene");
    else
      readExit(*exit, problems);
  for (const document::Node *other : scene.others)
    if (reference)
      document::Reader(*other, problems)
          .refuseElement("is not supported in this scene");
    else
      checkOther(*other, problems);
  if ((!supported && !reference) || !scene.firstResponder)
    problems.add("Only storyboards whose scenes have a view, table view, "
                 "collection view, page, hosting, player, navigation, tab "
                 "bar or split view controller and a First Responder are "
                 "supported.");
  // A controller that nothing can reach has no NIB, and Apple's ibtool leaves
  // its scene out.
  else if (!controller->reachable)
    document::Reader(*scene.node, problems).skip();
}

// Which segue gave a controller its simulated bars, for the editor.
void readTieBreakers(document::Reader &root, document::Problems &problems) {
  const document::Node *list =
      root.child("inferredMetricsTieBreakers", "");
  if (!list)
    return;
  document::Reader all(*list, problems);
  for (const document::Node *node : list->getChildren())
    if (node->getName() == "segue")
      document::Reader(*node, problems).reference("reference");
}

bool checkStoryboard(const Storyboard &storyboard,
                     const document::Document &document,
                     const document::Head &head, document::Problems &problems) {
  for (const Scene &scene : storyboard.scenes)
    checkScene(storyboard, scene, head, problems);
  checkRelationships(storyboard, problems);
  checkSegues(storyboard, document, problems);
  if (storyboard.scenes.empty())
    problems.add("Storyboards without a scene are not supported.");
  // The model has already read what it says.
  document::Reader root(document.getRoot(), problems);
  root.reference("initialViewController");
  readTieBreakers(root, problems);
  return problems.empty();
}

// The frames of all views, which are those of the document.
void readFrames(const document::Node &node, document::Problems &problems,
                nib::Frames &frames) {
  const nib::Element *element =
      nib::findElement(Elements, ElementCount, node.getName());
  if (element && (element->roles & nib::IsView))
    frames.read(node, element->roles & nib::MayBeEmpty, problems);
  // Without a frame, Apple's ibtool makes a content view and a refresh
  // control 1000 by 1000.
  if ((isContentView(node) || node.getName() == "refreshControl") &&
      !frames.find(node))
    frames.set(node, nib::Rect{0, 0, 1000, 1000});
  for (const document::Node *child : node.getChildren())
    readFrames(*child, problems, frames);
}

// Whether a segue leads to each controller from one that is in a container,
// directly or by other segues, also relationship segues.
std::vector<bool> findBehindContainers(const Storyboard &storyboard) {
  std::vector<size_t> destinations(storyboard.segues.size(), NoController);
  for (size_t i = 0; i < storyboard.controllers.size(); ++i)
    for (size_t segue : storyboard.controllers[i].incoming)
      destinations[segue] = i;
  std::vector<bool> inside(storyboard.controllers.size(), false),
      behind = inside;
  std::vector<size_t> pending;
  const auto add = [&](size_t controller) {
    if (!inside[controller]) {
      inside[controller] = true;
      pending.push_back(controller);
    }
  };
  for (size_t i = 0; i < storyboard.segues.size(); ++i)
    if (destinations[i] != NoController &&
        storyboard.segues[i].source->getName() == "containerView")
      add(destinations[i]);
  while (!pending.empty()) {
    const size_t at = pending.back();
    pending.pop_back();
    for (size_t segue :
         storyboard.scenes[storyboard.controllers[at].scene].segues)
      if (destinations[segue] != NoController &&
          storyboard.segues[segue].source->getName() != "containerView") {
        behind[destinations[segue]] = true;
        add(destinations[segue]);
      }
  }
  return behind;
}

// The <containerView> that an embed segue puts the controller into, or null.
// Apple's ibtool gives its view the size of that. With containers of several
// sizes, or another segue to the controller, it gives it another size from run
// to run, unless the controller has a size of its own.
const document::Node *findContainer(const Storyboard &storyboard,
                                    const Controller &controller,
                                    const nib::Frames &frames, bool behind,
                                    document::Problems &problems) {
  const document::Node *found = nullptr, *other = nullptr;
  bool several = false;
  for (size_t i : controller.incoming) {
    const Segue &segue = storyboard.segues[i];
    const std::string *kind = document::findValue(*segue.node, "kind");
    if (!kind)
      continue;
    if (*kind != "embed") {
      other = segue.node;
      continue;
    }
    if (found) {
      const nib::Rect *size = frames.find(*found);
      const nib::Rect *frame = frames.find(*segue.source);
      several = several || !size || !frame || frame->width != size->width ||
                frame->height != size->height;
    }
    found = segue.source;
  }
  if (found && (several || other) &&
      !document::findChild(*controller.node, "size", "freeformSize"))
    problems.add(*controller.node,
                 "A view controller in containers of several sizes, or in one "
                 "and the destination of another segue, is not supported.");
  // Apple's ibtool gives its view the size of the container, too.
  if (!found && behind &&
      !document::findChild(*controller.node, "size", "freeformSize"))
    problems.add(*controller.node,
                 "A view controller that a segue leads to from one in a "
                 "container is not supported.");
  return found;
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

// The tintColor of the document has to be a color that is supported. Only the
// view of a controller gets it (colors.h).
void readDocumentTint(const nib::Pass &pass) {
  document::Reader root(pass.document.getRoot(), pass.problems);
  if (const document::Node *node = root.child("color", "tintColor")) {
    const nib::Part none;
    nib::Builder builder(pass, none);
    makeColor(*node, builder);
  }
}

// The <objects> of a XIB.
bool readXib(const document::Document &document, document::Problems &problems,
             std::vector<const document::Node *> &objects) {
  document::Reader root(document.getRoot(), problems);
  // The device only decides what the editor shows.
  if (const document::Node *node = root.child("device", "")) {
    document::Reader device(*node, problems);
    device.text("id", "");
    device.text("orientation", "");
    readDeviceDisplay(device);
    readAdaptation(device, problems);
  }
  readAccessibilityOverrides(root, problems);
  readDesignables(root, problems);
  const document::Node *list = root.child("objects", "");
  if (!list) {
    problems.add("The document has no objects.");
    return false;
  }
  document::Reader all(*list, problems);
  objects = list->getChildren();
  // A view controller of a XIB is not written like one of a storyboard.
  for (const document::Node *object : objects)
    if (getControllerClass(object->getName()))
      problems.add(*object, "<" + object->getName() +
                                "> as an object of a XIB is not supported.");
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

// The number in front of the first dot, or 0.
int64_t getMajorVersion(const std::string *version) {
  int64_t number = 0;
  if (version)
    for (const char c : *version) {
      if (c < '0' || c > '9' || number > 1000000)
        break;
      number = number * 10 + (c - '0');
    }
  return number;
}

// Apple's ibtool compiles a document of an old editor in other ways, such as
// other colors and fonts of buttons up to version 3600 of the plugIn, and
// adds layout guides below tools version 11200 although the document uses safe
// areas.
void checkEditorVersion(const document::Document &document,
                        const document::Head &head,
                        document::Problems &problems) {
  const document::Node &root = document.getRoot();
  const int64_t tools =
      getMajorVersion(document::findValue(root, "toolsVersion"));
  if (head.safeAreas && tools && tools < 11200)
    problems.add(root, "A document with safe areas and a toolsVersion below "
                       "11200 is not supported.");
  int64_t plugIn = 0;
  for (const document::Node *dependencies : root.getChildren())
    if (dependencies->getName() == "dependencies")
      for (const document::Node *node : dependencies->getChildren())
        if (node->getName() == "plugIn")
          plugIn = getMajorVersion(document::findValue(*node, "version"));
  // The lowest version that was measured to compile like a current one.
  if (plugIn < 6000)
    problems.add(root, "A document without the <plugIn> of the Cocoa Touch "
                       "editor, version 6000 or later, is not supported.");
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
  checkEditorVersion(document, head, problems);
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
    const nib::Pass pass = {
        document, head,         target,   rules, resources::NIB_UIKIT,
        Elements, ElementCount, problems, frames};
    readDocumentTint(pass);
    util::Bytes data;
    if (!makeXibNib(pass, objects, data))
      return false;
    result.nibs.push_back(nib::Nib{std::string(), std::move(data)});
    return true;
  }
  Storyboard storyboard;
  if (!readStoryboard(document, problems, storyboard) ||
      !checkStoryboard(storyboard, document, head, problems))
    return false;

  nib::Frames frames;
  for (const Archive &archive : storyboard.archives)
    if (archive.kind == Archive::VIEW)
      for (const document::Node *root : archive.part.roots)
        readFrames(*root, problems, frames);
  // The views in the bars are in the NIBs of the controllers.
  for (const Controller &controller : storyboard.controllers)
    if (controller.reachable)
      for (const document::Node *part : getViewItems(*controller.node))
        readFrames(*part, problems, frames);
  // Apple's ibtool also gives a view the size of a container whose embed segue
  // is in a scene that it leaves out.
  for (const Segue &segue : storyboard.segues) {
    const size_t source = storyboard.scenes[segue.scene].controller;
    if (segue.source->getName() == "containerView" &&
        (source == NoController ||
         !storyboard.controllers[source].reachable))
      frames.read(*segue.source, false, problems);
  }
  bool sized = false;
  const std::vector<bool> behind = findBehindContainers(storyboard);
  for (const Archive &archive : storyboard.archives)
    if (archive.kind == Archive::VIEW) {
      sized = true;
      sizeControllerView(
          document, target, *archive.principal,
          findContainer(storyboard, storyboard.controllers[archive.controller],
                        frames, behind[archive.controller], problems),
          problems, frames);
    }
  if (!sized)
    readUnusedDevice(document, target, problems);
  const nib::Pass pass = {
      document, head,         target,   rules, resources::NIB_UIKIT,
      Elements, ElementCount, problems, frames};
  readDocumentTint(pass);
  // The outside objects get their numbers before any NIB is made, since a NIB
  // can have another one inside.
  std::vector<std::vector<const document::Node *>> outside(
      storyboard.controllers.size());
  for (const Archive &archive : storyboard.archives)
    if (archive.kind == Archive::VIEW)
      outside[archive.controller] = numberOutside(archive, pass);
  std::vector<util::Bytes> data(storyboard.archives.size());
  for (Archive::Kind kind : {Archive::VIEW, Archive::CONTROLLER})
    for (size_t i = 0; i < storyboard.archives.size(); ++i) {
      const Archive &archive = storyboard.archives[i];
      if (archive.kind != kind)
        continue;
      const bool made =
          kind == Archive::VIEW
              ? makeViewNib(pass, archive, outside[archive.controller], data[i])
              : makeControllerNib(pass, archive, outside, data[i]);
      if (!made || !problems.empty())
        return false;
    }

  for (size_t i = 0; i < storyboard.archives.size(); ++i)
    result.nibs.push_back(
        nib::Nib{storyboard.archives[i].name, std::move(data[i])});
  result.info = storyboard.makeInfo();
  return true;
}

} // namespace uikit
