/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "appkit/storyboard.h"

#include <array>
#include <map>
#include <set>

#include "appkit/compile.h"
#include "appkit/connections.h"
#include "appkit/object-data.h"
#include "appkit/scene.h"
#include "appkit/views.h"
#include "document/reader.h"
#include "nib/custom-class.h"

namespace appkit {

namespace {

// A view controller or a window controller with its scene.
struct Controller {
  const document::Node *node;
  const document::Node *firstResponder;
  bool isWindow;
  nib::ClassAttributes customClass;
  std::string identifier; // storyboardIdentifier
  std::string name;       // of its NIB
  // Of a view controller.
  const document::Node *view = nullptr;
  std::string viewName;  // of the NIB of the view
  // Whether the NIB of the view refers to its controller.
  bool referenced = false;
  bool content = false;  // of a window controller
  // Of a window controller.
  const document::Node *window = nullptr;
  const document::Node *segue = nullptr;
  size_t child = 0;            // the content view controller
  bool ownsWindowOutlet = false; // an outlet "window" of the document
  std::string uuid;
  bool reachable = false;
  bool ownNib = false;
};

// A fixed UUID for a controller, where Apple's ibtool takes a random one at
// each run: the two hashes of the text of the document, continued with the id
// of the controller.
std::string makeUUID(const document::Document &document,
                     const std::string &id) {
  std::array<uint64_t, 2> words = document.getHash();
  for (uint64_t &word : words)
    for (const unsigned char byte : '\n' + id)
      word = (word ^ byte) * 0x100000001b3u;
  // Version 4, variant 1.
  words[0] = (words[0] & ~uint64_t(0xf000)) | 0x4000;
  words[1] = (words[1] & ~(uint64_t(3) << 62)) | (uint64_t(2) << 62);
  std::string uuid;
  for (int i = 0; i < 32; ++i) {
    if (i == 8 || i == 12 || i == 16 || i == 20)
      uuid += '-';
    uuid += "0123456789ABCDEF"[words[i / 16] >> (60 - 4 * (i % 16)) & 15];
  }
  return uuid;
}

void refuseElement(const document::Node &node, const char *why,
                   document::Problems &problems) {
  document::Reader(node, problems).refuseElement(why);
}

// The parts of a <windowController>.
void readWindowController(document::Reader &reader, Controller &controller,
                          document::Problems &problems) {
  controller.window = reader.child("window", "window");
  const document::Node *list = reader.child("connections", "");
  if (list) {
    document::Reader all(*list, problems);
    for (const document::Node *node : list->getChildren()) {
      if (node->getName() == "segue") {
        document::Reader segue(*node, problems);
        segue.requireID();
        if (segue.text("kind", "") != "relationship")
          segue.refuse("kind");
        if (segue.text("relationship", "") !=
            "window.shadowedContentViewController")
          segue.refuse("relationship");
        segue.reference("destination");
        if (controller.segue)
          segue.refuseElement("is a second content segue, which is not "
                              "supported");
        controller.segue = node;
      } else if (node->getName() == "outlet") {
        // Apple's ibtool writes the outlet of the window itself.
        document::Reader outlet(*node, problems);
        outlet.requireID();
        if (outlet.text("property", "") != "window" || !controller.window ||
            outlet.reference("destination") != controller.window)
          outlet.refuseElement("of a window controller is not supported");
        if (controller.ownsWindowOutlet)
          outlet.refuseElement("is a second outlet \"window\", which is not "
                               "supported");
        controller.ownsWindowOutlet = true;
      }
    }
  }
  if (!controller.window || !controller.segue)
    reader.refuseElement("without a window and a content view controller is "
                         "not supported");
  if (!controller.window)
    return;
  if (const document::Node *view =
          document::findChild(*controller.window, "view", "contentView"))
    if (document::findChild(*view, "subviews", "") ||
        document::findChild(*view, "constraints", ""))
      refuseElement(*view, "with views in the window of a window controller "
                           "is not supported",
                    problems);
}

// False without a controller that can be compiled.
bool readController(const storyboard::Scene &scene,
                    document::Problems &problems, Controller &controller) {
  controller.node = nullptr;
  controller.firstResponder = nullptr;
  for (const document::Node *object : scene.objects) {
    const std::string &name = object->getName();
    if (!controller.node &&
        (name == "viewController" || name == "windowController")) {
      controller.node = object;
    } else if (!controller.firstResponder && name == "customObject" &&
               document::findValue(*object, "sceneMemberID")) {
      controller.firstResponder = object;
      readFirstResponder(*object, problems);
    } else {
      refuseElement(*object, "is not supported in this scene", problems);
    }
  }
  if (!controller.node || !controller.firstResponder) {
    problems.add("Only storyboards whose scenes have an application, a view "
                 "controller or a window controller and a First Responder "
                 "are supported.");
    return false;
  }

  document::Reader reader(*controller.node, problems);
  controller.isWindow = controller.node->getName() == "windowController";
  if (!reader.requireID())
    return false;
  if (reader.text("sceneMemberID", "") != "viewController")
    reader.refuse("sceneMemberID");
  if (reader.has("storyboardIdentifier")) {
    controller.identifier = reader.text("storyboardIdentifier", "");
    if (controller.identifier.empty())
      reader.refuse("storyboardIdentifier");
  }
  controller.customClass = nib::readClass(reader);
  nib::checkCustomClass(reader, controller.customClass, nullptr);
  if (controller.isWindow) {
    readWindowController(reader, controller, problems);
  } else {
    controller.view = reader.child("view", "view");
    if (!controller.view)
      reader.refuseElement("without a view is not supported");
    else
      checkViews(*controller.view, problems);
  }
  controller.name =
      !controller.identifier.empty()
          ? controller.identifier
          : (controller.isWindow ? "NSWindowController-"
                                 : "NSViewController-") +
                controller.node->getID();
  if (controller.view) {
    controller.viewName =
        controller.node->getID() + "-view-" + controller.view->getID();
  }
  return true;
}

// The content view controllers, and what has a NIB.
void findReachable(const document::Document &document,
                   std::vector<Controller> &controllers,
                   document::Problems &problems) {
  document::Reader root(document.getRoot(), problems);
  // By the ids of the controllers.
  std::map<std::string, size_t> index;
  for (size_t i = 0; i < controllers.size(); ++i)
    index[controllers[i].node->getID()] = i;
  const document::Node *initial = nullptr;
  if (root.has("initialViewController")) {
    initial = root.reference("initialViewController");
    if (!initial || !index.count(initial->getID()))
      root.refuse("initialViewController");
  }
  std::set<std::string> names = {MainMenuName};
  for (Controller &controller : controllers) {
    controller.ownNib = controller.node == initial ||
                        !controller.identifier.empty();
    controller.reachable = controller.ownNib;
    if (controller.ownNib && !names.insert(controller.name).second)
      refuseElement(*controller.node,
                    "with the name of another NIB is not supported",
                    problems);
  }
  for (Controller &controller : controllers) {
    if (!controller.isWindow)
      continue;
    // Which NIBs one that is left out would have is not known.
    if (!controller.reachable)
      refuseElement(*controller.node,
                    "that nothing can reach is not supported", problems);
    if (!controller.segue)
      continue;
    const std::string *id =
        document::findValue(*controller.segue, "destination");
    const auto at = id ? index.find(*id) : index.end();
    if (at == index.end() || controllers[at->second].isWindow) {
      refuseElement(*controller.segue, "needs a view controller", problems);
      continue;
    }
    Controller &content = controllers[at->second];
    if (content.content)
      refuseElement(*controller.segue,
                    "to the content of another window is not supported",
                    problems);
    content.content = content.reachable = true;
    controller.child = at->second;
  }
}

// An object of another NIB.
resources::Object *makePlaceholder(resources::Graph &graph,
                                   const char *identifier) {
  resources::Object *placeholder = graph.make("NSNibExternalObjectPlaceholder",
                                              "NSNibExternalObjectPlaceholder");
  placeholder->setObject("NSExternalObjectPlaceholderIdentifier",
                         graph.text("NSString", identifier));
  return placeholder;
}

void appendObject(ObjectData &data, resources::Object *object,
                  resources::Object *parent) {
  data.objects.push_back(object);
  data.parents.push_back(parent);
}

// The object of a controller; the one of a view controller also loads its
// view.
resources::Object *makeController(const Controller &controller,
                                  nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const char *original =
      controller.isWindow ? "IBNSWindowController" : "NSViewController";
  const char *plain =
      controller.isWindow ? "NSWindowController" : "NSViewController";
  document::Reader reader(*controller.node, builder.getPass().problems);
  // A view controller with a NIB of its own is swappable without a class.
  const bool swapped = !controller.customClass.name.empty() ||
                       (!controller.isWindow && controller.ownNib);
  resources::Object *object =
      swapped ? nib::makeSwapper(reader, builder, controller.customClass,
                                 original)
              : graph.make(plain, plain);
  if (!controller.isWindow) {
    object->setObject("NSNibName",
                      graph.text("NSString", controller.viewName));
    if (!controller.identifier.empty())
      object->setObject("NSStoryboardIdentifier",
                        graph.text("NSString", controller.identifier));
    resources::Object *table = graph.dictionary(
        builder.getPass().target.deployment >= target::Version(15, 0)
            ? "NSMutableDictionary"
            : "NSDictionary");
    if (controller.referenced) {
      table->append(graph.text("NSString", "UpstreamPlaceholder-1"), object);
    }
    object->setObject("NSExternalObjectsTableForViewLoading", table);
  }
  object->setInteger("showSeguePresentationStyle", 0);
  object->setObject("uniqueIdentifierForStoryboardCompilation",
                    graph.text("NSString", controller.uuid));
  if (!controller.isWindow && controller.ownNib)
    object->setBoolean("connectionsRequireClassSwapperForStoryboardCompilation",
                       true);
  return object;
}

// The view of a window without a <view key="contentView">.
resources::Object *makeContentView(const document::Node &window,
                                   nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const document::Node *rect =
      document::findChild(window, "rect", "contentRect");
  if (!rect)
    return nullptr;
  resources::Object *view = graph.make("NSView", "NSView");
  view->setObject("NSNextResponder", nullptr);
  view->setObject("NSNibTouchBar", nullptr);
  view->setInteger("NSvFlags", 256);
  // The window has read and checked them.
  document::Reader size(*rect, builder.getPass().problems);
  view->setObject("NSFrameSize",
                  graph.text("NSString", formatSize(size.number("width", 0),
                                                    size.number("height", 0))));
  view->setBoolean("NSViewWantsBestResolutionOpenGLSurface", true);
  view->setObject("IBNSSafeAreaLayoutGuide", nullptr);
  view->setObject("IBNSLayoutMarginsGuide", nullptr);
  view->setInteger("IBNSClipsToBounds", 0);
  return view;
}

bool finishNib(nib::Builder &builder, const document::Node *firstResponder,
               const std::function<void(ObjectData &)> &collect,
               const std::string &name, nib::Result &result) {
  util::Bytes bytes;
  if (!writeNib(builder, firstResponder, collect, bytes))
    return false;
  result.nibs.push_back(nib::Nib{name, std::move(bytes)});
  return true;
}

// The NIB of a view controller with an identifier or as the initial one.
bool writeControllerNib(const nib::Pass &pass, const Controller &controller,
                        nib::Result &result) {
  const nib::Part part;
  nib::Builder builder(pass, part);
  resources::Graph &graph = builder.getGraph();
  resources::Object *object = makeController(controller, builder);
  const auto collect = [&](ObjectData &data) {
    data.owner = makeStandIn(builder, "NSObject");
    resources::Object *storyboard =
        makePlaceholder(graph, "NSStoryboardPlaceholder");
    appendObject(data, object, nullptr);
    appendObject(data, makeStandIn(builder, "NSApplication"), nullptr);
    appendObject(data, storyboard, nullptr);
    data.connectors = {
        makeOutletConnector(graph, data.owner, object, "sceneController"),
        makeOutletConnector(graph, object, storyboard, "storyboard")};
  };
  return finishNib(builder, controller.firstResponder, collect,
                   controller.name, result);
}

// Whether a connector has 'object' at an end.
bool isConnected(const std::vector<resources::Object *> &connectors,
                 const resources::Object *object) {
  for (const resources::Object *connector : connectors)
    for (const resources::Object::Member &member : connector->getMembers())
      if (member.object == object)
        return true;
  return false;
}

// The NIB of the view, whose File's Owner the controller is not: it stands
// for itself there as "UpstreamPlaceholder-1", if a connection needs it, which
// sets controller.referenced.
bool writeViewNib(const nib::Pass &pass, Controller &controller,
                  nib::Result &result) {
  nib::Part part;
  part.roots = {controller.view};
  nib::Builder builder(pass, part);
  resources::Graph &graph = builder.getGraph();
  resources::Object *placeholder =
      makePlaceholder(graph, "UpstreamPlaceholder-1");
  builder.setStandIn(*controller.node, placeholder, /*connected=*/true);
  Constraints constraints;
  readConstraints(part.roots, builder, constraints);
  resources::Object *view = builder.compile(*controller.view);
  ViewConstraints archived;
  makeConstraints(constraints, builder, archived);
  const auto collect = [&](ObjectData &data) {
    data.owner = makeStandIn(builder, "NSObject");
    if (!view)
      return;
    addXibTree(*controller.view, archived, builder, data);
    appendObject(data, makeStandIn(builder, "NSApplication"), nullptr);
    controller.referenced = isConnected(data.connectors, placeholder);
    if (controller.referenced)
      appendObject(data, placeholder, nullptr);
    data.connectors.insert(
        data.connectors.begin(),
        makeOutletConnector(graph, data.owner, view, "view"));
    data.visibleWindows.clear();
  };
  return finishNib(builder, controller.firstResponder, collect,
                   controller.viewName, result);
}

bool writeWindowNib(const nib::Pass &pass, const Controller &controller,
                    const Controller &content, nib::Result &result) {
  nib::Part part;
  part.roots = {controller.window};
  nib::Builder builder(pass, part);
  resources::Graph &graph = builder.getGraph();
  resources::Object *object = makeController(controller, builder);
  resources::Object *child = makeController(content, builder);
  builder.setStandIn(*controller.node, object, /*connected=*/false);
  builder.setStandIn(*content.node, child, /*connected=*/false);
  const document::Node *view =
      document::findChild(*controller.window, "view", "contentView");
  // With the outlet in the document, Apple's ibtool makes no view, unless the
  // window controller has a custom class.
  resources::Object *made = nullptr;
  if (!view && (!controller.ownsWindowOutlet ||
                !controller.customClass.name.empty()))
    made = makeContentView(*controller.window, builder);
  builder.getNamed(ContentViewName) = made;
  Constraints constraints;
  readConstraints(part.roots, builder, constraints);
  resources::Object *window = builder.compile(*controller.window);
  ViewConstraints archived;
  makeConstraints(constraints, builder, archived);
  if (!window)
    return false;
  object->setObject("IBWindowTemplate", window);
  object->setObject("IBWindowTemplateContentViewController", child);
  if (!controller.identifier.empty())
    object->setObject("explicitStoryboardIdentifier",
                      graph.text("NSString", controller.identifier));

  const auto collect = [&](ObjectData &data) {
    data.owner = makeStandIn(builder, "NSObject");
    resources::Object *ofContent =
        makePlaceholder(graph, "NSStoryboardPlaceholder");
    resources::Object *ofWindow =
        makePlaceholder(graph, "NSStoryboardPlaceholder");
    appendObject(data, ofContent, nullptr);
    appendObject(data, object, nullptr);
    builder.setParent(*controller.window, object);
    addXibTree(*controller.window, archived, builder, data);
    if (made)
      appendObject(data, made, window);
    appendObject(data, child, window);
    appendObject(data, makeStandIn(builder, "NSApplication"), nullptr);
    appendObject(data, ofWindow, nullptr);

    resources::Object *attribute =
        graph.make("NSIBUserDefinedRuntimeAttributesConnector",
                   "NSIBUserDefinedRuntimeAttributesConnector");
    resources::Object *values = graph.list("NSArray");
    values->append(child);
    resources::Object *paths = graph.list("NSArray");
    paths->append(graph.text("NSString", "contentViewController"));
    attribute->setObject("NSObject", window);
    attribute->setObject("NSValues", values);
    attribute->setObject("NSKeyPaths", paths);
    std::vector<resources::Object *> own = {
        makeOutletConnector(graph, data.owner, object, "sceneController"),
        makeOutletConnector(graph, child, ofContent, "storyboard"),
        makeOutletConnector(graph, object, ofWindow, "storyboard"),
        makeOutletConnector(graph, object, window, "window")};
    data.connectors.insert(data.connectors.begin(), own.begin(), own.end());
    data.connectors.push_back(attribute);
    data.visibleWindows.clear();
  };
  return finishNib(builder, controller.firstResponder, collect,
                   controller.name, result);
}

plist::Value makeInfo(const document::Node &root, bool application,
                      const std::vector<Controller> &controllers) {
  plist::Value names = plist::makeDict();
  plist::Value uuids = plist::makeDict();
  std::string entry;
  if (application)
    names.set(MainMenuName, plist::makeString(MainMenuName));
  bool any = false;
  const std::string *initial =
      document::findValue(root, "initialViewController");
  for (const Controller &controller : controllers) {
    if (!controller.ownNib)
      continue;
    names.set(controller.name, plist::makeString(controller.name));
    uuids.set(controller.name, plist::makeString(controller.uuid));
    any = true;
    if (initial && controller.node->getID() == *initial)
      entry = controller.name;
  }
  plist::Value info = plist::makeDict();
  info.set("NSStoryboardMainMenu", plist::makeString(MainMenuName));
  info.set("NSViewControllerIdentifiersToNibNames", names);
  if (any)
    info.set("NSViewControllerIdentifiersToUUIDs", uuids);
  if (!entry.empty())
    info.set("NSStoryboardDesignatedEntryPointIdentifier",
             plist::makeString(entry));
  info.set("NSStoryboardVersion", plist::makeInteger(1));
  return info;
}

} // unnamed namespace

bool compileStoryboard(const nib::Pass &pass, nib::Frames &frames,
                       nib::Result &result) {
  document::Problems &problems = pass.problems;
  std::vector<storyboard::Scene> scenes;
  if (!storyboard::readScenes(pass.document, problems, scenes))
    return false;
  Scene application;
  std::vector<Controller> controllers;
  for (const storyboard::Scene &scene : scenes) {
    bool isApplication = false;
    for (const document::Node *object : scene.objects)
      isApplication |= object->getName() == "application";
    if (isApplication) {
      if (application.application) {
        problems.add(*scene.node, "A storyboard with two applications is not "
                                  "supported.");
        return false;
      }
      if (!readScene(scene, problems, application))
        return false;
      continue;
    }
    Controller controller;
    if (!readController(scene, problems, controller))
      return false;
    controllers.push_back(controller);
  }
  findReachable(pass.document, controllers, problems);
  if (!problems.empty())
    return false;
  for (Controller &controller : controllers)
    controller.uuid = makeUUID(pass.document, controller.node->getID());

  for (const document::Node *object : application.objects)
    readFrames(*object, frames, problems);
  for (const Controller &controller : controllers)
    readFrames(controller.isWindow ? *controller.window : *controller.view,
               frames, problems);

  if (application.application) {
    util::Bytes bytes;
    if (!compileMainMenu(pass, application, bytes))
      return false;
    result.nibs.push_back(nib::Nib{MainMenuName, std::move(bytes)});
  }
  // The NIBs of the views come first: they tell which controllers their
  // connections need.
  std::vector<nib::Result> views(controllers.size());
  for (size_t i = 0; i < controllers.size(); ++i)
    if (!controllers[i].isWindow &&
        !writeViewNib(pass, controllers[i], views[i]))
      return false;
  for (size_t i = 0; i < controllers.size(); ++i) {
    const Controller &controller = controllers[i];
    if (controller.isWindow) {
      if (!writeWindowNib(pass, controller, controllers[controller.child],
                          result))
        return false;
      continue;
    }
    // Apple's ibtool leaves out a controller that nothing can reach; it is
    // still checked.
    if (controller.reachable)
      for (nib::Nib &nib : views[i].nibs)
        result.nibs.push_back(std::move(nib));
    if (controller.ownNib && !writeControllerNib(pass, controller, result))
      return false;
  }
  result.info = makeInfo(pass.document.getRoot(),
                         application.application != nullptr, controllers);
  return true;
}

} // namespace appkit
