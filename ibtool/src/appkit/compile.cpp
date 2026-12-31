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

#include "appkit/compile.h"

#include <string>
#include <utility>
#include <vector>

#include "appkit/connections.h"
#include "appkit/constraints.h"
#include "appkit/elements.h"
#include "appkit/views.h"
#include "appkit/object-data.h"
#include "appkit/scene.h"
#include "document/head.h"
#include "document/reader.h"
#include "nib/class-rules.h"

namespace appkit {

namespace {

// The parts of the document that the NIB is made of.
struct Contents {
  Contents() : firstResponder(nullptr) {}

  nib::Part part;
  const document::Node *firstResponder;
  Scene scene; // of a storyboard
};

void readXib(const document::Document &document, document::Problems &problems,
             Contents &contents) {
  document::Reader root(document.getRoot(), problems);
  const document::Node *objects = root.child("objects", "");
  if (!objects) {
    problems.add("The document has no objects.");
    return;
  }

  document::Reader list(*objects, problems);
  bool hasOwner = false, hasApplication = false;
  for (const document::Node *child : objects->getChildren()) {
    const bool custom = child->getName() == "customObject";
    if (custom && child->getID() == "-1") {
      // The First Responder is not archived.
      document::Reader reader(*child, problems);
      if (reader.text("customClass", "") != "FirstResponder")
        reader.refuse("customClass");
      contents.firstResponder = child;
      continue;
    }
    hasOwner = hasOwner || (custom && child->getID() == "-2");
    hasApplication = hasApplication || (custom && child->getID() == "-3");
    contents.part.roots.push_back(child);
  }
  if (!hasOwner || !hasApplication || !contents.firstResponder)
    problems.add("The document needs the File's Owner, the First Responder "
                 "and the Application.");
}

// The frames of the views at 'node' and below.
void readFrames(const document::Node &node, nib::Frames &frames,
                document::Problems &problems) {
  const nib::Element *element =
      nib::findElement(Elements, ElementCount, node.getName());
  if (element && (element->roles & nib::IsView)) {
    frames.read(node, element->roles & nib::MayBeEmpty, problems);
    const nib::Rect *frame = frames.find(node);
    if (frame && !isKeptRect(*frame))
      document::Reader(node, problems)
          .refuseElement("with so large a frame is not supported");
  }
  for (const document::Node *child : node.getChildren())
    readFrames(*child, frames, problems);
}

// The objects with a node in the order of the archive: the ones of 'node' and
// below, those of one parent from the last to the first if 'reverse'.
void addTree(const document::Node &node, bool reverse, nib::Builder &builder,
             std::vector<const document::Node *> &nodes) {
  if (builder.findObject(node))
    nodes.push_back(&node);
  const auto &children = node.getChildren();
  for (size_t i = 0; i < children.size(); ++i)
    addTree(*children[reverse ? children.size() - 1 - i : i], reverse,
            builder, nodes);
}

void addObject(const document::Node &node, nib::Builder &builder,
               ObjectData &data) {
  data.objects.push_back(builder.findObject(node));
  data.parents.push_back(builder.getParent(node));
}

resources::Object *makeStandIn(nib::Builder &builder, const char *className) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *object = graph.make("NSCustomObject", "NSCustomObject");
  object->setObject("NSClassName", graph.text("NSString", className));
  return object;
}

// The objects of 'node' and below in the order of the document. The
// constraints of a view come after everything inside of it, in their own
// order.
void addXibTree(const document::Node &node, const ViewConstraints &constraints,
                nib::Builder &builder, ObjectData &data) {
  if (node.getName() != "constraint" && builder.findObject(node)) {
    if (node.getID() == "-2" && node.getName() == "customObject")
      data.owner = builder.findObject(node);
    else
      addObject(node, builder, data);
  }
  for (const document::Node *child : node.getChildren())
    addXibTree(*child, constraints, builder, data);
  const auto own = constraints.find(node.getIndex());
  if (own != constraints.end())
    for (const document::Node *constraint : own->second)
      addObject(*constraint, builder, data);
}

// The objects of the application's scene: those of the scene, a stand-in for
// the application and the main menu.
void collectScene(const Contents &contents, nib::Builder &builder,
                  ObjectData &data) {
  data.owner = makeStandIn(builder, "NSObject");
  // From macOS 15.0 on, the items of the main menu are in reverse order.
  const bool reverse =
      builder.getPass().target.deployment >= target::Version(15, 0);

  std::vector<const document::Node *> nodes, mainMenu;
  for (const document::Node *object : contents.scene.objects) {
    if (object != contents.scene.application) {
      // The menus of the scene are the other way round than the main menu,
      // at every level.
      addTree(*object, !reverse, builder, nodes);
      continue;
    }
    if (builder.findObject(*object))
      nodes.push_back(object);
    for (const document::Node *child : object->getChildren())
      if (child->getName() == "menu")
        addTree(*child, reverse, builder, mainMenu);
  }
  for (const document::Node *node : nodes)
    addObject(*node, builder, data);
  data.objects.push_back(makeStandIn(builder, "NSApplication"));
  data.parents.push_back(nullptr);
  for (const document::Node *node : mainMenu)
    addObject(*node, builder, data);
}

} // unnamed namespace

bool compile(const document::Document &document, const target::Target &target,
             nib::Result &result, document::Problems &problems) {
  result = nib::Result();

  resources::ClassRules rules;
  std::string error;
  if (!rules.parse(nib::AppKitClassRules, nib::AppKitClassRuleCount, error)) {
    problems.add("Internal error: " + error + ".");
    return false;
  }

  document::Head head;
  if (!document::readHead(document, problems, head))
    return false;
  if (head.ios) {
    problems.add("iOS documents are not supported yet.");
    return false;
  }

  Contents contents;
  if (head.storyboard) {
    if (!readScene(document, problems, contents.scene))
      return false;
    contents.part.roots = contents.scene.objects;
    contents.firstResponder = contents.scene.firstResponder;
  } else {
    readXib(document, problems, contents);
  }

  nib::Frames frames;
  for (const document::Node *root : contents.part.roots)
    readFrames(*root, frames, problems);
  const nib::Pass pass = {document,     head,
                          target,       rules,
                          resources::NIB_APPKIT,
                          Elements,     ElementCount,
                          problems,     frames};
  nib::Builder builder(pass, contents.part);
  Constraints constraints;
  readConstraints(contents.part.roots, builder, constraints);
  for (const document::Node *root : contents.part.roots)
    builder.compile(*root);
  ViewConstraints archived;
  makeConstraints(constraints, builder, archived);

  ObjectData data;
  data.visibleWindows = builder.getVisibleWindows();
  data.emptyArray = builder.getNamed("emptyArray");
  data.early = makeEarlyConnectors(builder);
  data.connectors = makeConnectors(builder, contents.firstResponder);
  if (head.storyboard)
    collectScene(contents, builder, data);
  else
    addXibTree(document.getRoot(), archived, builder, data);
  if (!problems.empty() || !data.owner)
    return false;

  util::Bytes bytes;
  if (!builder.finish(*makeRoot(builder.getGraph(), data), bytes))
    return false;

  if (head.storyboard) {
    result.nibs.push_back(nib::Nib{MainMenuName, std::move(bytes)});
    result.info = makeStoryboardInfo();
  } else {
    result.nibs.push_back(nib::Nib{std::string(), std::move(bytes)});
  }
  return true;
}

} // namespace appkit
