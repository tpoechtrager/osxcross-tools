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

#include "uikit/bar-items.h"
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
#include "uikit/gestures.h"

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
                     {},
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
      std::stable_sort(nodes.begin(), nodes.end(),
                       [controller](const document::Node *first,
                                    const document::Node *second) {
                         return getTemplateRank(*first, *controller) <
                                getTemplateRank(*second, *controller);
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
        // No controller has an <exit>.
        const size_t controller = findController(target);
        if (controller != NoController)
          storyboard.controllers[controller].incoming.push_back(
              storyboard.segues.size());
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
    controllers[parent].relationships.push_back(segue.node);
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
                      {TopObject::FIRST_RESPONDER,
                       storyboard.scenes[controller.scene].firstResponder}};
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

  // The controller and every place below it where a child is, depth first.
  // Apple's ibtool writes a child of two parents twice.
  std::vector<Member> &all = archive.members;
  std::vector<Member> pending = {
      {archive.principal, index, 0, nullptr, {}, false}};
  while (!pending.empty()) {
    const Member member = pending.back();
    pending.pop_back();
    const size_t at = all.size();
    all.push_back(member);
    const Controller &controller = controllers[member.controller];
    for (size_t i = controller.children.size(); i-- > 0;) {
      const size_t child = controller.children[i];
      bool cycle = child == index;
      for (size_t up = at; up && !cycle; up = all[up].parent)
        cycle = child == all[up].controller;
      // Shared children of shared children double with every level.
      if (cycle || all.size() + pending.size() >= MaxPlaces) {
        problems.add(*controllers[child].node,
                     cycle ? "A view controller that is its own child is not "
                             "supported."
                           : "A view controller with this many children is not "
                             "supported.");
        pending.clear();
        all.resize(1);
        break;
      }
      pending.push_back({controllers[child].node, child, at,
                         controller.relationships[i], {}, false});
    }
  }

  for (size_t i = 1; i < all.size(); ++i)
    archive.topLevel.push_back({TopObject::CHILD_PLACEHOLDER, all[i].node});
  archive.topLevel.push_back({TopObject::FILES_OWNER, nullptr});
  archive.topLevel.push_back(
      {TopObject::FIRST_RESPONDER,
       storyboard.scenes[controllers[index].scene].firstResponder});
  archive.topLevel.push_back({TopObject::STORYBOARD, nullptr});
  // The controller and the objects beside it and its children, by the class
  // that Interface Builder names them with, and of one class as listed here.
  std::vector<std::pair<std::string, const document::Node *>> objects;
  const char *className = getControllerClass(archive.principal->getName());
  objects.emplace_back(className ? className : "", archive.principal);
  std::set<size_t> seen;
  for (Member &member : all) {
    if (!seen.insert(member.controller).second)
      continue;
    const Controller &controller = controllers[member.controller];
    archive.part.roots.push_back(controller.node);
    const std::vector<const document::Node *> &others =
        storyboard.scenes[controller.scene].others;
    archive.part.roots.insert(archive.part.roots.end(), others.begin(),
                              others.end());
    for (const document::Node *other : sortRecognizers(others)) {
      const char *recognizer = getRecognizerClass(other->getName());
      objects.emplace_back(recognizer ? recognizer : "", other);
    }
    if (controller.view)
      archive.part.excluded.push_back(controller.view);
    if (controller.refreshControl)
      archive.part.excluded.push_back(controller.refreshControl);
    for (size_t i : storyboard.scenes[controller.scene].segues) {
      const Segue &segue = storyboard.segues[i];
      const size_t destination = findController(segue.destination);
      // The destination of an unwind segue is an <exit>, which has no NIB.
      if (!segue.relationship)
        member.segues.emplace_back(segue.node,
                                   destination == NoController
                                       ? nullptr
                                       : &controllers[destination].name);
    }
    for (size_t i : controller.incoming)
      if (document::findValue(*storyboard.segues[i].node,
                              "destinationCreationSelector"))
        member.created = true;
  }
  std::stable_sort(objects.begin(), objects.end(),
                   [](const std::pair<std::string, const document::Node *> &a,
                      const std::pair<std::string, const document::Node *> &b) {
                     return a.first < b.first;
                   });
  for (const auto &object : objects)
    archive.topLevel.push_back({TopObject::OBJECT, object.second});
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

// One <connections> list. A segue stands for its template.
void Model::readList(const document::Node &source,
                     const document::Node &list) {
  for (const document::Node *child : list.getChildren()) {
    // Relationship segues make children, a segue of a controller is only a
    // template, and a preview segue has no destination. An embed segue has no
    // trigger, but an outlet from its template.
    if (child->getName() == "segue" &&
        !getAttribute(*child, "destination").empty() &&
        getAttribute(*child, "kind") != "relationship" &&
        !getControllerClass(source.getName()))
      connections.push_back(
          getAttribute(*child, "kind") == "embed"
              ? Connection{Connection::EMBED, child, &source, &source}
              : Connection{Connection::SEGUE, child, &source, child});
  }
  const size_t first = connections.size();
  readConnectionList(source, list, document, problems, connections);
  for (size_t i = first; i < connections.size(); ++i)
    if (!connections[i].destination ||
        getAttribute(*connections[i].node,
                     connections[i].kind == Connection::ACTION ? "selector"
                                                               : "property")
            .empty())
      problems.add(*connections[i].node,
                   document::describe(*connections[i].node) +
                       " needs a name and a destination.");
  connections.erase(
      std::remove_if(connections.begin() + first, connections.end(),
                     [](const Connection &connection) {
                       return !connection.destination;
                     }),
      connections.end());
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
          view && (connection.kind == Connection::SEGUE ||
                   connection.kind == Connection::EMBED)
              ? connection.node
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

bool readStoryboard(const document::Document &document,
                    document::Problems &problems, Storyboard &storyboard) {
  return Model(document, problems, storyboard).read();
}

} // namespace uikit
