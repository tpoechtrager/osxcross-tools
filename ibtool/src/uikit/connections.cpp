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

#include "uikit/connections.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "uikit/connection-entries.h"
#include "uikit/containers.h"
#include "uikit/segues.h"
#include "uikit/static-cells.h"
#include "uikit/view-places.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

const document::Choice EventTypes[] = {
    {"touchDown", 1},
    {"touchDragInside", 4},
    {"touchDragOutside", 8},
    {"touchUpInside", 64},
    {"touchUpOutside", 128},
    {"valueChanged", 4096},
    {"primaryActionTriggered", 8192},
    {"editingDidBegin", 65536},
    {"editingChanged", 131072},
    {"editingDidEnd", 262144},
    {nullptr, 0}};

// Custom classes do not count.
std::string getBuilderClass(const document::Node &node,
                            const nib::Pass &pass) {
  if (node.getName() == "placeholder")
    return "IBProxyObject";
  // The template that the <segue> stands for.
  if (node.getName() == "segue") {
    const char *name = getSegueClass(node);
    return std::string("IB") + (name ? name : "");
  }
  const nib::Element *element = nib::findElement(
      pass.elements, pass.elementCount, node.getName());
  return std::string("IB") + (element ? element->className : "");
}

// What the order of the connections needs of one end.
struct End {
  std::string builderClass;
  int64_t place;
  const document::Node *outside; // 'node' if a proxy stands for it, else null
};

End describeEnd(const document::Node &node, const Surroundings &surroundings,
                const nib::Pass &pass) {
  const auto proxy = surroundings.proxies.find(&node);
  if (proxy == surroundings.proxies.end())
    return End{getBuilderClass(node, pass), int64_t(node.getIndex()), nullptr};
  if (!proxy->second.outside)
    return End{"IBProxyObject", -ProxyPlaces, nullptr};
  // Their places in the document only decide until the numbers are known.
  const size_t number = proxy->second.number;
  return End{"IBProxyObject",
             int64_t(number ? number : node.getIndex()) - ProxyPlaces, &node};
}

// The object of a node in this NIB, or the proxy for it.
resources::Object *findObject(const document::Node &node,
                              const Surroundings &surroundings,
                              nib::Builder &builder) {
  const auto proxy = surroundings.proxies.find(&node);
  if (proxy != surroundings.proxies.end())
    return proxy->second.object;
  if (node.getName() != "segue")
    return builder.findObject(node);
  const auto segueTemplate = surroundings.templatesBySegue.find(&node);
  return segueTemplate != surroundings.templatesBySegue.end()
             ? segueTemplate->second
             : nullptr;
}

std::string getAttribute(const document::Node &node, const char *name) {
  const std::string *value = document::findValue(node, name);
  return value ? *value : std::string();
}

// The value of "eventType", 0 without.
int64_t getEvents(const document::Node &node) {
  const std::string name = getAttribute(node, "eventType");
  for (const document::Choice *choice = EventTypes; choice->name; ++choice)
    if (name == choice->name)
      return choice->value;
  return 0;
}

// The place of an outlet or an action in its list.
ConnectionEntry makeEntry(const Connection &read,
                          const Surroundings &surroundings,
                          const nib::Pass &pass,
                          const Connections &connections) {
  if (read.kind == Connection::EMBED) {
    const End from = describeEnd(*read.node, surroundings, pass);
    const End to = describeEnd(*read.destination, surroundings, pass);
    return ConnectionEntry{OTHER,
                 0,
                 "containerView",
                 from.builderClass,
                 to.builderClass,
                 from.place,
                 to.place,
                 nullptr,
                 from.outside,
                 false};
  }
  const document::Node &source = *read.source;
  const bool action = read.kind == Connection::ACTION;
  const bool segue = read.kind == Connection::SEGUE;
  const bool ofTemplate = read.kind == Connection::TEMPLATE;
  const End from = describeEnd(source, surroundings, pass);
  const End to = describeEnd(*read.destination, surroundings, pass);
  const Group group =
      &source == surroundings.controller ? OF_CONTROLLER : OTHER;
  ConnectionEntry entry{group,
              action  ? getEvents(*read.node)
              : segue ? getTriggerEvents(source)
                      : 0,
              segue        ? "perform:"
              : ofTemplate ? getTemplateOutlet(*read.node)
                           : getAttribute(*read.node,
                                   action ? "selector" : "property"),
              from.builderClass,
              to.builderClass,
              from.place,
              to.place,
              nullptr,
              from.outside ? from.outside : to.outside,
              false};
  const auto child = connections.childPlaces.find(&source);
  if (child != connections.childPlaces.end()) {
    entry.group = OF_CHILD;
    entry.source = child->second;
  }
  const auto item = surroundings.itemPlaces.find(&source);
  if (item != surroundings.itemPlaces.end())
    entry.source = item->second;
  if (!connections.viewPlaces.empty() && !surroundings.proxies.count(&source)) {
    const auto place = connections.viewPlaces.find(&source);
    if (place != connections.viewPlaces.end())
      entry.source = place->second;
    else
      entry.unplaced = true;
  }
  return entry;
}

// The collection of 'read', which is new if the list had none of its source
// and label.
Collection &findCollection(const Connection &read,
                           const Surroundings &surroundings,
                           const nib::Pass &pass, Connections &connections) {
  const std::string label = getAttribute(*read.node, "property");
  const auto at = connections.groups.emplace(
      std::make_pair(read.source, label), connections.collections.size());
  if (!at.second)
    return connections.collections[at.first->second];
  connections.collections.push_back(Collection{
      read.source, label, getAttribute(*read.node, "collectionClass"), {}, {}});
  Collection &collection = connections.collections.back();
  if (const document::Node *outside =
          describeEnd(*read.source, surroundings, pass).outside)
    collection.outside.push_back(outside);
  return collection;
}

void readConnection(const Connection &read, const Surroundings &surroundings,
                    nib::Builder &builder, Connections &connections) {
  const nib::Pass &pass = builder.getPass();
  resources::Graph &graph = builder.getGraph();
  const bool action = read.kind == Connection::ACTION;
  if (read.kind == Connection::EMBED) {
    resources::Object *source =
        findObject(*read.node, surroundings, builder);
    resources::Object *destination =
        findObject(*read.destination, surroundings, builder);
    if (!source || !destination)
      return;
    ConnectionEntry connection =
        makeEntry(read, surroundings, pass, connections);
    connection.connector = graph.make("UIRuntimeOutletConnection",
                                      "UIRuntimeOutletConnection");
    connection.connector->setObject("UILabel",
                                    graph.text("NSString", connection.label));
    connection.connector->setObject("UISource", source);
    connection.connector->setObject("UIDestination", destination);
    connections.outlets.push_back(connection);
    return;
  }
  // The template reads the <segue>.
  if (read.kind == Connection::SEGUE || read.kind == Connection::TEMPLATE) {
    const char *connector = read.kind == Connection::SEGUE
                                ? "UIRuntimeEventConnection"
                                : "UIRuntimeOutletConnection";
    resources::Object *destination =
        findObject(*read.destination, surroundings, builder);
    if (!destination)
      return;
    ConnectionEntry connection =
        makeEntry(read, surroundings, pass, connections);
    connection.connector = graph.make(connector, connector);
    connection.connector->setObject("UILabel",
                                    graph.text("NSString", connection.label));
    connection.connector->setObject(
        "UISource", findObject(*read.source, surroundings, builder));
    connection.connector->setObject("UIDestination", destination);
    if (connection.events)
      connection.connector->setInteger("UIEventMask", connection.events);
    (read.kind == Connection::SEGUE ? connections.actions
                                    : connections.outlets)
        .push_back(connection);
    return;
  }
  document::Reader entry(*read.node, pass.problems);
  if (!entry.requireID())
    return;
  const std::string label = entry.text(action ? "selector" : "property", "");
  const document::Node *node = entry.reference("destination");
  resources::Object *destination =
      node ? findObject(*node, surroundings, builder) : nullptr;
  if (label.empty() || !destination || node->getName() == "viewLayoutGuide") {
    entry.refuseElement("needs a name and a destination that is a view, a "
                        "constraint or a proxy");
    return;
  }

  if (read.kind == Connection::COLLECTION) {
    const std::string className = entry.text("collectionClass", "");
    if (!className.empty() && className != "NSMutableArray") {
      entry.refuse("collectionClass");
      return;
    }
    // Recognizers are added to those of the view with or without it. With a
    // class for the collection it was not measured.
    if (entry.yes("appends") &&
        (label != "gestureRecognizers" || !className.empty()))
      entry.refuse("appends");
    Collection &group =
        findCollection(read, surroundings, pass, connections);
    if (group.className != className)
      entry.refuse("collectionClass");
    group.members.push_back(destination);
    return;
  }

  ConnectionEntry connection =
      makeEntry(read, surroundings, pass, connections);
  // Without the attribute there are no events in the NIB.
  if (action)
    entry.choice("eventType", EventTypes, 0);
  connection.connector = graph.make(
      action ? "UIRuntimeEventConnection" : "UIRuntimeOutletConnection",
      action ? "UIRuntimeEventConnection" : "UIRuntimeOutletConnection");
  connection.connector->setObject("UILabel", graph.text("NSString", label));
  connection.connector->setObject(
      "UISource", findObject(*read.source, surroundings, builder));
  connection.connector->setObject("UIDestination", destination);
  if (connection.events)
    connection.connector->setInteger("UIEventMask", connection.events);
  (action ? connections.actions : connections.outlets).push_back(connection);
}

resources::Object *makeCollection(const Collection &collection,
                                  const Surroundings &surroundings,
                                  nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *members = graph.list("NSMutableArray");
  for (resources::Object *member : collection.members)
    members->append(member);
  resources::Object *connector =
      graph.make("UIRuntimeOutletCollectionConnection",
                 "UIRuntimeOutletCollectionConnection");
  connector->setObject("UILabel", graph.text("NSString", collection.label));
  connector->setObject(
      "UISource", findObject(*collection.source, surroundings, builder));
  connector->setObject("UIDestination", members);
  connector->setObject(
      "runtimeCollectionClassName",
      graph.text("NSString", collection.className.empty()
                                 ? "NSArray"
                                 : collection.className));
  // A view adds its recognizers to those that it already has.
  connector->setBoolean("addsContentToExistingCollection",
                        collection.className.empty() &&
                            collection.label == "gestureRecognizers");
  return connector;
}

// An outlet that the NIB has and the document does not.
ConnectionEntry makeOwnOutlet(Group group, const char *label,
                              resources::Object &source,
                              const std::string &sourceClass, int64_t from,
                              resources::Object &destination,
                              const std::string &destinationClass, int64_t to,
                              resources::Graph &graph) {
  ConnectionEntry own{group, 0,  label,   sourceClass, destinationClass,
                      from,  to, nullptr, nullptr,     false};
  own.connector = graph.make("UIRuntimeOutletConnection",
                             "UIRuntimeOutletConnection");
  own.connector->setObject("UILabel", graph.text("NSString", label));
  own.connector->setObject("UISource", &source);
  own.connector->setObject("UIDestination", &destination);
  return own;
}

void sortEntries(Connections &connections) {
  for (std::vector<ConnectionEntry> *kind :
       {&connections.outlets, &connections.actions})
    std::stable_sort(kind->begin(), kind->end());
}

// The objects outside of the NIB in the order in which the list first names
// them, which numbers their proxies. Where the order of the list itself
// depends on more than what was measured, two new objects are one too many.
std::vector<const document::Node *>
orderOutside(const Connections &connections, const document::Node &view,
             document::Problems &problems) {
  std::vector<const document::Node *> order;
  std::set<const document::Node *> numbered;
  // Segue templates get the numbers after all other objects.
  const auto number = [&](const document::Node *node) {
    if (node && node->getName() != "segue" && numbered.insert(node).second)
      order.push_back(node);
  };

  // Apple's ibtool does not number several collections in the order of their
  // labels or of the document.
  std::set<const document::Node *> collected;
  size_t collections = 0;
  for (const Collection &collection : connections.collections) {
    collections += !collection.outside.empty();
    collected.insert(collection.outside.begin(), collection.outside.end());
  }
  if (collections > 1 && collected.size() > 1)
    problems.add(view, "Several outlet collections that name different "
                       "objects outside of the view are not supported.");
  for (const Collection &collection : connections.collections)
    for (const document::Node *node : collection.outside)
      number(node);

  // Of connections that only their places tell apart, Apple's ibtool does not
  // always number in the order of the list. It does in a view with static
  // cells where all of them name tap recognizers, which was measured, but not
  // where the controller is among them.
  for (const std::vector<ConnectionEntry> *kind :
       {&connections.outlets, &connections.actions})
    for (size_t first = 0, end = 0; first < kind->size(); first = end) {
      std::set<const document::Node *> added;
      bool recognizers = hasStaticCells(view);
      for (end = first;
           end < kind->size() && (*kind)[end].equalsUpToPlaces((*kind)[first]);
           ++end) {
        const document::Node *node = (*kind)[end].outside;
        if (!node || node->getName() == "segue")
          continue;
        recognizers &= node->getName() == "tapGestureRecognizer";
        if (!numbered.count(node))
          added.insert(node);
      }
      if (added.size() > 1 && !recognizers)
        problems.add(view, "Connections \"" + (*kind)[first].label +
                               "\" that differ only in the object outside of "
                               "the view are not supported.");
      for (size_t i = first; i < end; ++i)
        number((*kind)[i].outside);
    }
  return order;
}

} // unnamed namespace

std::vector<Connection> readXibConnections(nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  std::vector<Connection> connections;
  for (const document::Node *node : builder.getNodes()) {
    if (isUnlisted(*node, builder))
      continue;
    // Also an empty list counts as read.
    if (const document::Node *list =
            document::Reader(*node, problems).child("connections", "")) {
      document::Reader(*list, problems);
      readConnectionList(*node, *list, builder.getPass().document, problems,
                         connections);
    }
  }
  return connections;
}

std::vector<const document::Node *>
numberOutside(const Archive &archive, const nib::Pass &pass) {
  Surroundings surroundings;
  for (const document::Node *node : archive.outside)
    surroundings.proxies[node] = {nullptr, true, 0};
  for (const TopObject &object : archive.topLevel)
    if (object.kind == TopObject::FIRST_RESPONDER && object.node)
      surroundings.proxies[object.node] = {nullptr, false, 0};

  Connections connections;
  connections.viewPlaces = placeViews(*archive.principal, false,
                                      archive.kind == Archive::CELL);
  // The prototypes in a view share its numbers.
  std::vector<const Archive *> parts{&archive};
  for (const auto &cell : archive.cells)
    parts.push_back(cell.get());
  for (const Archive *part : parts)
    for (const Connection &read : part->connections) {
      // What is wrong with one is reported when the NIB is made.
      if (!read.destination)
        continue;
      if (read.kind == Connection::COLLECTION) {
        Collection &collection =
            findCollection(read, surroundings, pass, connections);
        if (const document::Node *outside =
                describeEnd(*read.destination, surroundings, pass).outside)
          collection.outside.push_back(outside);
        continue;
      }
      ConnectionEntry entry =
          makeEntry(read, surroundings, pass, connections);
      // Only the list of the own ones has an order that is not known then.
      entry.unplaced = entry.unplaced && part == &archive;
      (read.kind == Connection::ACTION || read.kind == Connection::SEGUE
           ? connections.actions
           : connections.outlets)
          .push_back(entry);
    }
  sortEntries(connections);
  for (const std::vector<ConnectionEntry> *kind :
       {&connections.outlets, &connections.actions})
    for (size_t i = 1; i < kind->size(); ++i)
      if (((*kind)[i - 1].unplaced || (*kind)[i].unplaced) &&
          (*kind)[i].equalsUpToPlaces((*kind)[i - 1]))
        pass.problems.add(*archive.principal,
                          "Connections \"" + (*kind)[i].label +
                              "\" of equal objects that are not views are "
                              "not supported.");
  std::vector<const document::Node *> order =
      orderOutside(connections, *archive.principal, pass.problems);
  if (hasStaticCells(*archive.principal))
    checkStaticCollections(archive, pass.problems);
  for (const document::Node *node : orderTemplates(archive, pass.problems))
    order.push_back(node);
  return order;
}

resources::Object *
makeConnections(const std::vector<Connection> &read,
                const Surroundings &surroundings, nib::Builder &builder) {
  const nib::Pass &pass = builder.getPass();
  resources::Graph &graph = builder.getGraph();
  Connections connections;
  if (surroundings.view) {
    const End to = describeEnd(*surroundings.view, surroundings, pass);
    connections.outlets.push_back(makeOwnOutlet(
        OTHER, "view", *surroundings.owner, "IBProxyObject", OwnerPlace,
        *findObject(*surroundings.view, surroundings, builder),
        to.builderClass, to.place, graph));
    connections.viewPlaces =
        placeViews(*surroundings.view, false, false);
  }
  if (surroundings.controller) {
    const End to = describeEnd(*surroundings.controller, surroundings, pass);
    resources::Object &controller =
        *findObject(*surroundings.controller, surroundings, builder);
    // The storyboard is a proxy that no connection of the document names. A
    // reference to another storyboard does not have it.
    if (surroundings.controller->getName() != "viewControllerPlaceholder")
      connections.outlets.push_back(makeOwnOutlet(
          STORYBOARD, "storyboard", controller, to.builderClass, to.place,
          *surroundings.storyboard, "IBProxyObject", OwnerPlace, graph));
    connections.outlets.push_back(makeOwnOutlet(
        OTHER, "sceneViewController", *surroundings.owner, "IBProxyObject",
        OwnerPlace, controller, to.builderClass, to.place, graph));
    for (size_t i = 0; i < surroundings.children.size(); ++i) {
      const Surroundings::Child &child = surroundings.children[i];
      if (!child.storyboard)
        continue;
      ConnectionEntry entry = makeOwnOutlet(
          CHILD_STORYBOARD, "storyboard",
          *findObject(*child.node, surroundings, builder), std::string(),
          int64_t(i), *child.storyboard, "IBProxyObject", OwnerPlace, graph);
      // The navigation and tab bar controllers come first.
      entry.events = isContainer(*child.node) ? 0 : 1;
      connections.outlets.push_back(entry);
    }
    // A popover gets its button, which the template does not keep itself.
    for (size_t i = 0; i < surroundings.templates.size(); ++i) {
      const Surroundings::Template &entry = surroundings.templates[i];
      const std::string id =
          getAttribute(*entry.segue, "popoverAnchorBarButtonItem");
      const document::Node *anchor =
          id.empty() ? nullptr : pass.document.find(id);
      resources::Object *item =
          anchor ? builder.findObject(*anchor) : nullptr;
      if (!item)
        continue;
      const End end = describeEnd(*anchor, surroundings, pass);
      connections.outlets.push_back(makeOwnOutlet(
          OTHER, "anchorBarButtonItem", *entry.object,
          getBuilderClass(*entry.segue, pass),
          int64_t(entry.place) * TemplatePlaces - int64_t(i), *item,
          end.builderClass, end.place, graph));
    }
    // Of one class and one controller, the last template has the first outlet.
    for (size_t i = 0; i < surroundings.templates.size(); ++i) {
      const Surroundings::Template &entry = surroundings.templates[i];
      const End owner = describeEnd(*entry.controller, surroundings, pass);
      connections.outlets.push_back(makeOwnOutlet(
          OTHER, "viewController", *entry.object,
          getBuilderClass(*entry.segue, pass),
          int64_t(entry.place) * TemplatePlaces - int64_t(i),
          *findObject(*entry.controller, surroundings, builder),
          owner.builderClass, owner.place, graph));
    }
  }
  for (size_t i = 0; i < surroundings.children.size(); ++i)
    connections.childPlaces[surroundings.children[i].node] = int64_t(i);
  if (surroundings.prototype)
    connections.viewPlaces =
        placeViews(*surroundings.prototype, false, true);
  std::set<const document::Node *> listed;
  for (const Connection &connection : read) {
    const document::Node &source = *connection.source;
    // A storyboard has connections of every element, also of those that
    // become no object. Those stay unread.
    if (!findObject(source, surroundings, builder)) {
      pass.problems.add(*connection.node,
                        document::describe(*connection.node) +
                            " is a connection of " +
                            document::describe(source) +
                            ", which has no object in the NIB.");
      continue;
    }
    // Its list counts as read with it.
    if (listed.insert(&source).second)
      if (const document::Node *list =
              document::Reader(source, pass.problems).child("connections", ""))
        document::Reader(*list, pass.problems);
    readConnection(connection, surroundings, builder, connections);
  }
  // In a prototype the collections of one object follow the document. Those of
  // several objects do not in Apple's NIBs.
  if (surroundings.prototype)
    for (const Collection &collection : connections.collections)
      if (collection.source != connections.collections[0].source) {
        builder.getPass().problems.add(
            *surroundings.prototype,
            "Outlet collections of several objects in a prototype are not "
            "supported.");
        break;
      }
  sortEntries(connections);

  resources::Object *list = graph.list("NSArray");
  if (surroundings.dataSource)
    list->append(makeOwnOutlet(OTHER, "staticDataSource", *surroundings.owner,
                               "", OwnerPlace, *surroundings.dataSource, "",
                               0, graph)
                     .connector);
  // Apple's ibtool writes several collections in an order that changes from
  // run to run. These follow the document.
  for (const Collection &collection : connections.collections)
    list->append(makeCollection(collection, surroundings, builder));
  for (const std::vector<ConnectionEntry> *kind :
       {&connections.outlets, &connections.actions})
    for (const ConnectionEntry &entry : *kind)
      list->append(entry.connector);
  return list;
}

} // namespace uikit
