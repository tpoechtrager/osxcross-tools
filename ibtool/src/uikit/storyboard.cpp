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

#include "uikit/storyboard.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <set>
#include <tuple>
#include <utility>

#include "document/reader.h"
#include "storyboard/scene.h"
#include "uikit/controllers.h"

namespace uikit {

namespace {

// The most places for controllers that one NIB can have.
const size_t MaxPlaces = 1000;

std::string getAttribute(const document::Node &node, const char *name) {
  const std::string *value = document::findValue(node, name);
  return value ? *value : std::string();
}

const document::Node *findKeyed(const document::Node &node,
                                const std::string &key) {
  for (const document::Node *child : node.getChildren())
    if (child->getKey() == key)
      return child;
  return nullptr;
}

// The node and everything below it, in the order of the document.
void collectNodes(const document::Node &node,
                  std::vector<const document::Node *> &nodes) {
  nodes.push_back(&node);
  for (const document::Node *child : node.getChildren())
    collectNodes(*child, nodes);
}

class Model {
public:
  Model(const document::Document &document, document::Problems &problems,
        Storyboard &storyboard)
      : document(document), problems(problems), storyboard(storyboard) {}

  bool read();

private:
  void readObjects(const storyboard::Scene &scene);
  void readSegues();
  void findReachable();
  void findChildren();
  void nameControllers();
  void makeArchives();
  void makeViewArchive(size_t controller);
  void makeControllerArchive(size_t controller);
  void readConnections();
  void readList(const document::Node &source, const document::Node &list);
  void assignConnections();

  size_t findController(const document::Node *node) const;
  void addArchive(Archive &&archive);

  const document::Document &document;
  document::Problems &problems;
  Storyboard &storyboard;
  std::vector<Connection> connections;
  std::map<const document::Node *, size_t> controllerIndex;
};

void Model::readObjects(const storyboard::Scene &read) {
  Scene scene{read.node, NoController, nullptr, {}, {}, {}};
  for (const document::Node *object : read.objects) {
    const std::string &name = object->getName();
    if (getControllerClass(name) ||
        getAttribute(*object, "sceneMemberID") == "viewController") {
      if (scene.controller != NoController) {
        problems.add(*object, "A scene with two view controllers is not "
                              "supported.");
        continue;
      }
      if (!getControllerClass(name))
        problems.add(*object, document::describe(*object) +
                                  " is not a supported view controller.");
      scene.controller = storyboard.controllers.size();
      controllerIndex[object] = scene.controller;
      storyboard.controllers.push_back(
          Controller{object,
                     storyboard.scenes.size(),
                     findKeyed(*object, "view"),
                     findKeyed(*object, "refreshControl"),
                     std::string(),
                     false,
                     false,
                     false,
                     false,
                     {},
                     {NoArchive, NoArchive}});
    } else if (name == "placeholder" && !scene.firstResponder &&
               getAttribute(*object, "placeholderIdentifier") ==
                   "IBFirstResponder") {
      scene.firstResponder = object;
    } else if (name == "exit") {
      scene.exits.push_back(object);
    } else {
      scene.others.push_back(object);
    }
  }
  storyboard.scenes.push_back(std::move(scene));
}

size_t Model::findController(const document::Node *node) const {
  const auto found = controllerIndex.find(node);
  return found == controllerIndex.end() ? NoController : found->second;
}

void Model::readSegues() {
  for (size_t i = 0; i < storyboard.scenes.size(); ++i) {
    Scene &scene = storyboard.scenes[i];
    std::vector<const document::Node *> nodes;
    if (scene.controller != NoController) {
      const document::Node *controller =
          storyboard.controllers[scene.controller].node;
      collectNodes(*controller, nodes);
      std::stable_partition(nodes.begin(), nodes.end(),
                            [controller](const document::Node *node) {
                              return node->getName() == "connections" &&
                                     node->getParent() == controller;
                            });
    }
    for (const document::Node *other : scene.others)
      collectNodes(*other, nodes);
    for (const document::Node *node : nodes) {
      if (node->getName() != "connections" || !node->getParent())
        continue;
      for (const document::Node *child : node->getChildren()) {
        const std::string destination = getAttribute(*child, "destination");
        // A preview segue of Peek and Pop has no destination.
        if (child->getName() != "segue" || destination.empty())
          continue;
        const document::Node *target = document.find(destination);
        const bool relationship =
            getAttribute(*child, "kind") == "relationship";
        const bool unwind = getAttribute(*child, "kind") == "unwind";
        if (!target ||
            (unwind ? target->getName() != "exit"
                    : findController(target) == NoController)) {
          problems.add(*child, "The destination of " +
                                   document::describe(*child) +
                                   " is not supported.");
          continue;
        }
        scene.segues.push_back(storyboard.segues.size());
        storyboard.segues.push_back(Segue{child, node->getParent(), i,
                                          target, relationship});
      }
    }
  }
}

// Reachable are the initial controller, the ones with a storyboard identifier,
// and those that a segue leads to from a scene of a reachable one.
void Model::findReachable() {
  std::vector<Controller> &controllers = storyboard.controllers;
  std::vector<size_t> pending;
  const auto reach = [&](size_t controller) {
    if (controller != NoController && !controllers[controller].reachable) {
      controllers[controller].reachable = true;
      pending.push_back(controller);
    }
  };
  reach(storyboard.initial);
  for (size_t i = 0; i < controllers.size(); ++i)
    if (!getAttribute(*controllers[i].node, "storyboardIdentifier").empty())
      reach(i);
  while (!pending.empty()) {
    const size_t at = pending.back();
    pending.pop_back();
    for (size_t segue : storyboard.scenes[controllers[at].scene].segues)
      reach(findController(storyboard.segues[segue].destination));
  }
}

void Model::findChildren() {
  std::vector<Controller> &controllers = storyboard.controllers;
  for (const Segue &segue : storyboard.segues) {
    if (!segue.relationship)
      continue;
    const size_t parent = storyboard.scenes[segue.scene].controller;
    const size_t child = findController(segue.destination);
    if (parent == NoController ||
        controllers[parent].node != segue.source) {
      problems.add(*segue.node, "A relationship segue of another element "
                                "than a view controller is not supported.");
      continue;
    }
    controllers[parent].children.push_back(child);
    if (controllers[parent].reachable)
      controllers[child].inlined = true;
  }
}

// A NIB has the name of the storyboard identifier, else the one of the class
// and the id. A reference is always named like that.
void Model::nameControllers() {
  std::vector<Controller> &controllers = storyboard.controllers;
  std::vector<bool> destination(controllers.size(), false);
  for (const Segue &segue : storyboard.segues) {
    const size_t source = storyboard.scenes[segue.scene].controller;
    if (!segue.relationship && source != NoController &&
        controllers[source].reachable) {
      const size_t found = findController(segue.destination);
      if (found != NoController)
        destination[found] = true;
    }
  }

  std::set<std::string> names;
  for (size_t i = 0; i < controllers.size(); ++i) {
    Controller &controller = controllers[i];
    const document::Node &node = *controller.node;
    const bool reference = node.getName() == "viewControllerPlaceholder";
    const std::string identifier =
        reference ? std::string()
                  : getAttribute(node, "storyboardIdentifier");
    const char *className = getControllerClass(node.getName());
    controller.name = !identifier.empty()
                          ? identifier
                          : std::string(className ? className
                                                  : "UIViewController") +
                                "-" + node.getID();
    controller.ownNib = controller.reachable &&
                        (i == storyboard.initial || !identifier.empty() ||
                         destination[i]);
    controller.external = reference && controller.reachable;
    if (controller.external && document::findValue(node, "bundleIdentifier"))
      problems.add(node, "A reference to a storyboard of another bundle is "
                         "not supported.");
    if (controller.ownNib && !names.insert(controller.name).second)
      problems.add(node, "Two view controllers with the name \"" +
                             controller.name + "\" are not supported.");
  }
}

void Model::addArchive(Archive &&archive) {
  storyboard.controllers[archive.controller].archives[archive.kind] =
      storyboard.archives.size();
  storyboard.archives.push_back(std::move(archive));
}

void Model::makeViewArchive(size_t index) {
  const Controller &controller = storyboard.controllers[index];
  Archive archive;
  archive.kind = Archive::VIEW;
  archive.name = getViewNibName(*controller.node, *controller.view);
  archive.controller = index;
  archive.principal = controller.view;
  archive.topLevel = {{TopObject::FILES_OWNER, nullptr},
                      {TopObject::FIRST_RESPONDER, nullptr}};
  archive.part.roots.push_back(controller.view);
  if (controller.refreshControl)
    archive.part.roots.push_back(controller.refreshControl);
  for (const document::Node *root : archive.part.roots)
    archive.topLevel.push_back({TopObject::OBJECT, root});
  addArchive(std::move(archive));
}

// A controller NIB has the controller, the objects beside it, and the same of
// its children, which are inside of it.
void Model::makeControllerArchive(size_t index) {
  const std::vector<Controller> &controllers = storyboard.controllers;
  Archive archive;
  archive.kind = Archive::CONTROLLER;
  archive.name = controllers[index].name;
  archive.controller = index;
  archive.principal = controllers[index].node;

  // The controller and every place below it where a child is, breadth first.
  // Apple's ibtool writes a child of two parents twice.
  struct Place {
    size_t controller;
    size_t parent; // in `all`
  };
  std::vector<Place> all = {{index, 0}};
  for (size_t i = 0; i < all.size(); ++i)
    for (size_t child : controllers[all[i].controller].children) {
      bool cycle = child == index;
      for (size_t at = i; at && !cycle; at = all[at].parent)
        cycle = child == all[at].controller;
      // Shared children of shared children double with every level.
      if (cycle || all.size() >= MaxPlaces) {
        problems.add(*controllers[child].node,
                     cycle ? "A view controller that is its own child is not "
                             "supported."
                           : "A view controller with this many children is not "
                             "supported.");
        all.resize(1);
        break;
      }
      all.push_back({child, i});
    }

  for (size_t i = 1; i < all.size(); ++i)
    archive.topLevel.push_back(
        {TopObject::CHILD_PLACEHOLDER, controllers[all[i].controller].node});
  archive.topLevel.push_back({TopObject::FILES_OWNER, nullptr});
  archive.topLevel.push_back({TopObject::FIRST_RESPONDER, nullptr});
  archive.topLevel.push_back({TopObject::STORYBOARD, nullptr});
  std::set<size_t> seen;
  for (const Place &place : all) {
    if (!seen.insert(place.controller).second)
      continue;
    const Controller &controller = controllers[place.controller];
    archive.part.roots.push_back(controller.node);
    for (const document::Node *other :
         storyboard.scenes[controller.scene].others) {
      archive.part.roots.push_back(other);
      archive.topLevel.push_back({TopObject::OBJECT, other});
    }
    if (controller.view)
      archive.part.excluded.push_back(controller.view);
    if (controller.refreshControl)
      archive.part.excluded.push_back(controller.refreshControl);
  }
  archive.topLevel.push_back({TopObject::OBJECT, controllers[index].node});
  addArchive(std::move(archive));
}

void Model::makeArchives() {
  for (size_t i = 0; i < storyboard.controllers.size(); ++i) {
    const Controller &controller = storyboard.controllers[i];
    if (controller.ownNib)
      makeControllerArchive(i);
    if (controller.reachable && controller.view)
      makeViewArchive(i);
  }
}

// One <connections> list, whose outlets have to have different names.
void Model::readList(const document::Node &source,
                     const document::Node &list) {
  std::set<std::string> outlets, collections;
  std::set<std::tuple<std::string, std::string, std::string>> actions;
  for (const document::Node *child : list.getChildren()) {
    const std::string &name = child->getName();
    const std::string destination = getAttribute(*child, "destination");
    if (name == "segue") {
      // Relationship segues make children, a segue of a controller is only a
      // template, and a preview segue has no destination.
      const std::string kind = getAttribute(*child, "kind");
      if (!destination.empty() && kind != "relationship" &&
          !getControllerClass(source.getName()))
        connections.push_back(
            Connection{Connection::SEGUE, child, &source, child});
      continue;
    }
    if (name != "outlet" && name != "action" && name != "outletCollection")
      continue;
    const std::string label =
        getAttribute(*child, name == "action" ? "selector" : "property");
    const document::Node *target = document.find(destination);
    if (label.empty() || !target) {
      problems.add(*child, document::describe(*child) +
                               " needs a name and a destination.");
      continue;
    }
    Connection::Kind kind = Connection::OUTLET;
    if (name == "action") {
      kind = Connection::ACTION;
      if (!actions
               .insert(std::make_tuple(label,
                                       getAttribute(*child, "eventType"),
                                       destination))
               .second)
        problems.add(*child, document::describe(*child) +
                                 " repeats an action, which is not "
                                 "supported.");
    } else if (name == "outletCollection") {
      kind = Connection::COLLECTION;
      collections.insert(label);
    } else if (!outlets.insert(label).second) {
      problems.add(*child, document::describe(*child) +
                               " is a second outlet \"" + label +
                               "\" of one object, which is not supported.");
    }
    connections.push_back(Connection{kind, child, &source, target});
  }
  for (const std::string &label : collections)
    if (outlets.count(label))
      problems.add(list, "An outlet and an outlet collection \"" + label +
                             "\" of one object are not supported.");
}

void Model::readConnections() {
  std::vector<const document::Node *> nodes;
  for (const Scene &scene : storyboard.scenes) {
    if (scene.controller != NoController)
      collectNodes(*storyboard.controllers[scene.controller].node, nodes);
    for (const document::Node *other : scene.others)
      collectNodes(*other, nodes);
  }
  for (const document::Node *node : nodes)
    if (const document::Node *list =
            document::findChild(*node, "connections", ""))
      readList(*node, *list);
}

// Which archives have which objects.
class Members {
public:
  explicit Members(const std::vector<Archive> &archives) {
    for (size_t i = 0; i < archives.size(); ++i) {
      for (const document::Node *node : archives[i].part.roots)
        roots[node].push_back(i);
      for (const document::Node *node : archives[i].part.excluded)
        excluded[node].push_back(i);
    }
  }

  // The archives that have the object, ascending.
  std::vector<size_t> find(const document::Node *node) const {
    std::vector<size_t> found;
    std::set<size_t> decided;
    for (; node; node = node->getParent()) {
      const auto without = excluded.find(node);
      if (without != excluded.end())
        decided.insert(without->second.begin(), without->second.end());
      const auto with = roots.find(node);
      if (with != roots.end())
        for (size_t archive : with->second)
          if (decided.insert(archive).second)
            found.push_back(archive);
    }
    std::sort(found.begin(), found.end());
    return found;
  }

private:
  std::map<const document::Node *, std::vector<size_t>> roots, excluded;
};

// A connection that an object of a view has, or that leads to one, is in the
// NIB of the view; any other one is in the NIB of the controller that has both
// ends. Each NIB has its own proxy for the First Responder, and one for each
// other object that it does not have.
void Model::assignConnections() {
  std::set<const document::Node *> responders, reached;
  for (const Scene &scene : storyboard.scenes) {
    responders.insert(scene.firstResponder);
    if (scene.controller == NoController ||
        !storyboard.controllers[scene.controller].reachable)
      continue;
    std::vector<const document::Node *> nodes;
    collectNodes(*storyboard.controllers[scene.controller].node, nodes);
    for (const document::Node *other : scene.others)
      collectNodes(*other, nodes);
    reached.insert(nodes.begin(), nodes.end());
  }

  const Members members(storyboard.archives);
  std::vector<std::set<const document::Node *>> named(
      storyboard.archives.size());
  for (const Connection &connection : connections) {
    if (!reached.count(connection.source))
      continue;
    const document::Node *target = connection.kind == Connection::SEGUE
                                       ? nullptr
                                       : connection.destination;
    const std::vector<size_t> sources = members.find(connection.source);
    const std::vector<size_t> targets =
        target ? members.find(target) : std::vector<size_t>();
    std::vector<size_t> either;
    std::set_union(sources.begin(), sources.end(), targets.begin(),
                   targets.end(), std::back_inserter(either));
    const bool view =
        std::any_of(either.begin(), either.end(), [&](size_t archive) {
          return storyboard.archives[archive].kind == Archive::VIEW;
        });
    const bool responder = target && responders.count(target);
    bool assigned = false;
    for (size_t index : either) {
      Archive &archive = storyboard.archives[index];
      const bool source =
          std::binary_search(sources.begin(), sources.end(), index);
      const bool destination =
          std::binary_search(targets.begin(), targets.end(), index);
      if (view ? archive.kind != Archive::VIEW
               : archive.kind != Archive::CONTROLLER || !source ||
                     (target && !destination && !responder))
        continue;
      assigned = true;
      archive.connections.push_back(connection);
      // The template of a segue belongs to the controller.
      const document::Node *segueTemplate =
          connection.kind == Connection::SEGUE && view
              ? connection.destination
              : nullptr;
      for (const document::Node *end :
           {source ? nullptr : connection.source,
            !target || destination || responder ? nullptr : target,
            segueTemplate})
        if (end && named[index].insert(end).second)
          archive.outside.push_back(end);
    }
    // A segue of a controller that has no NIB of its own or of a parent.
    if (!assigned)
      problems.add(*connection.node,
                   document::describe(*connection.node) +
                       " connects objects that no NIB has together, which is "
                       "not supported.");
  }
}

bool Model::read() {
  std::vector<storyboard::Scene> scenes;
  if (!storyboard::readScenes(document, problems, scenes))
    return false;
  for (const storyboard::Scene &scene : scenes)
    readObjects(scene);
  const std::string initial =
      getAttribute(document.getRoot(), "initialViewController");
  if (!initial.empty()) {
    const document::Node *node = document.find(initial);
    storyboard.initial = node ? findController(node) : NoController;
    if (storyboard.initial == NoController)
      problems.add("The initial view controller is not one of a scene.");
  }
  readSegues();
  findReachable();
  findChildren();
  nameControllers();
  makeArchives();
  readConnections();
  assignConnections();
  return true;
}

} // unnamed namespace

const Archive *Storyboard::findArchive(Archive::Kind kind,
                                       size_t controller) const {
  const size_t index = controllers[controller].archives[kind];
  return index == NoArchive ? nullptr : &archives[index];
}

plist::Value Storyboard::makeInfo() const {
  plist::Value nibs = plist::makeDict();
  plist::Value references = plist::makeDict();
  for (const Controller &controller : controllers) {
    if (controller.ownNib)
      nibs.set(controller.name, plist::makeString(controller.name));
    if (!controller.external)
      continue;
    plist::Value reference = plist::makeDict();
    reference.set("UIReferencedStoryboardName",
                  plist::makeString(
                      getAttribute(*controller.node, "storyboardName")));
    const std::string identifier =
        getAttribute(*controller.node, "referencedIdentifier");
    if (!identifier.empty())
      reference.set("UIReferencedControllerIdentifier",
                    plist::makeString(identifier));
    references.set(controller.name, reference);
  }
  plist::Value info = plist::makeDict();
  if (initial != NoController)
    info.set("UIStoryboardDesignatedEntryPointIdentifier",
             plist::makeString(controllers[initial].name));
  info.set("UIViewControllerIdentifiersToNibNames", nibs);
  if (references.size())
    info.set("UIViewControllerIdentifiersToExternalStoryboardReferences",
             references);
  info.set("UIStoryboardVersion", plist::makeInteger(1));
  return info;
}

bool readStoryboard(const document::Document &document,
                    document::Problems &problems, Storyboard &storyboard) {
  return Model(document, problems, storyboard).read();
}

} // namespace uikit
