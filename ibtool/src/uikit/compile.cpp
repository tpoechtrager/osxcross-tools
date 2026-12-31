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
#include "uikit/accessibility.h"
#include "uikit/cells.h"
#include "uikit/connections.h"
#include "uikit/constraints.h"
#include "uikit/controllers.h"
#include "uikit/elements.h"
#include "uikit/layout.h"
#include "uikit/proxies.h"
#include "uikit/runtime-attributes.h"
#include "uikit/scene.h"
#include "uikit/size-classes.h"
#include "uikit/views.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

resources::Object *makeOutlet(resources::Graph &graph, const char *label,
                              resources::Object &source,
                              resources::Object &destination) {
  resources::Object *outlet = graph.make("UIRuntimeOutletConnection",
                                         "UIRuntimeOutletConnection");
  outlet->setObject("UILabel", graph.text("NSString", label));
  outlet->setObject("UISource", &source);
  outlet->setObject("UIDestination", &destination);
  return outlet;
}

// The object at the top of a NIB. All its empty lists are one object.
// The lists after 'objects' may be null.
resources::Object *makeRoot(resources::Graph &graph,
                            resources::Object &topLevel,
                            resources::Object &objects,
                            resources::Object *connections,
                            resources::Object *traitStorages,
                            resources::Object *keyValuePairs,
                            resources::Object *accessibility) {
  resources::Object *root = graph.make("NSObject", "NSObject");
  resources::Object *nothing = graph.list("NSArray");
  root->setObject("UINibTopLevelObjectsKey", &topLevel);
  root->setObject("UINibObjectsKey", &objects);
  root->setObject("UINibConnectionsKey",
                  connections ? connections : nothing);
  root->setObject("UINibVisibleWindowsKey", nothing);
  root->setObject("UINibAccessibilityConfigurationsKey",
                  accessibility ? accessibility : nothing);
  root->setObject("UINibTraitStorageListsKey",
                  traitStorages ? traitStorages : nothing);
  root->setObject("UINibKeyValuePairsKey",
                  keyValuePairs ? keyValuePairs : nothing);
  root->setInteger("IBUINibLNEVersionKey", 1);
  return root;
}

// The NIB of the view controller, which loads the NIB of its view.
bool makeControllerNib(const nib::Pass &pass, const Scene &scene,
                       util::Bytes &data) {
  const nib::Part part =
      makeControllerPart(*scene.controller, *scene.view);
  nib::Builder builder(pass, part);
  resources::Graph &graph = builder.getGraph();

  resources::Object *owner = makeProxy(graph, "IBFilesOwner");
  resources::Object *responder = makeProxy(graph, "IBFirstResponder");
  resources::Object *storyboard =
      makeProxy(graph, "UIStoryboardPlaceholder");
  resources::Object *controller = builder.compile(*scene.controller);
  if (!controller)
    return false;

  resources::Object *topLevel = graph.list("NSArray");
  resources::Object *objects = graph.list("NSArray");
  for (resources::Object *object :
       {owner, responder, storyboard, controller}) {
    topLevel->append(object);
    objects->append(object);
  }
  resources::Object *connections = graph.list("NSArray");
  connections->append(
      makeOutlet(graph, "storyboard", *controller, *storyboard));
  connections->append(
      makeOutlet(graph, "sceneViewController", *owner, *controller));
  return builder.finish(
      *makeRoot(graph, *topLevel, *objects, connections, nullptr, nullptr,
                nullptr),
      data);
}

// A safe area that no constraint uses is not in the NIB.
void leaveOutGuides(const document::Node &node, nib::Builder &builder) {
  if (node.getName() == "viewLayoutGuide" && builder.contains(node) &&
      !builder.findObject(node))
    builder.leaveOut(node);
  for (const document::Node *child : node.getChildren())
    leaveOutGuides(*child, builder);
}

resources::Object *unlessEmpty(resources::Object *list) {
  return list && !list->getItems().empty() ? list : nullptr;
}

// The NIB of these objects: all of a XIB, or the view of a controller, whose
// proxies and outlet are not in the document.
bool makeViewNib(const nib::Pass &pass,
                 const std::vector<const document::Node *> &roots,
                 bool ofController, util::Bytes &data) {
  nib::Part part;
  part.roots = roots;
  nib::Builder builder(pass, part);
  resources::Graph &graph = builder.getGraph();
  resources::Object *traitStorages = graph.list("NSArray");
  builder.getNamed(TraitStoragesName) = traitStorages;

  std::vector<resources::Object *> top;
  if (ofController)
    top = {makeProxy(graph, "IBFilesOwner"),
           makeProxy(graph, "IBFirstResponder")};
  for (const document::Node *root : roots) {
    readSizeClasses(*root, ofController, builder);
    findConstrained(*root, builder);
  }
  for (const document::Node *root : roots)
    if (resources::Object *compiled = builder.compile(*root))
      top.push_back(compiled);
    else if (ofController)
      return false;
  for (const document::Node *root : roots)
    leaveOutGuides(*root, builder);

  // What a XIB says about connections, accessibility and runtime attributes
  // was not measured for the view of a controller.
  resources::Object *connections = nullptr, *accessibility = nullptr;
  if (ofController) {
    connections = graph.list("NSArray");
    connections->append(makeOutlet(graph, "view", *top[0], *top[2]));
  } else {
    connections = makeConnections(builder);
    accessibility = makeAccessibility(builder);
  }
  addSizeClasses(roots, builder, *traitStorages);
  resources::Object *topLevel = graph.list("NSArray");
  for (resources::Object *object : top)
    topLevel->append(object);
  const std::vector<resources::Object *> all = listObjects(top, builder);
  resources::Object *listed = graph.list("NSArray");
  for (resources::Object *object : all)
    listed->append(object);
  resources::Object *pairs =
      ofController ? nullptr : makeKeyValuePairs(all, builder);
  return builder.finish(
      *makeRoot(graph, *topLevel, *listed, unlessEmpty(connections),
                unlessEmpty(traitStorages), unlessEmpty(pairs),
                unlessEmpty(accessibility)),
      data);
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
    if (!makeViewNib(pass, objects, false, data))
      return false;
    result.nibs.push_back(nib::Nib{std::string(), std::move(data)});
    return true;
  }
  Scene scene;
  if (!readScene(document, head, problems, scene))
    return false;

  nib::Frames frames;
  layOut(document, target, *scene.view, problems, frames);
  const nib::Pass pass = {document,     head,
                          target,       rules,
                          resources::NIB_UIKIT,
                          Elements,     ElementCount,
                          problems,     frames};
  const std::string controllerName =
      "UIViewController-" + scene.controller->getID();
  const std::string viewName =
      getViewNibName(*scene.controller, *scene.view);
  util::Bytes controller, view;
  if (!makeViewNib(pass, {scene.view}, true, view) || !problems.empty() ||
      !makeControllerNib(pass, scene, controller))
    return false;

  result.nibs.push_back(nib::Nib{controllerName, std::move(controller)});
  result.nibs.push_back(nib::Nib{viewName, std::move(view)});
  result.info = makeStoryboardInfo(controllerName);
  return true;
}

} // namespace uikit
