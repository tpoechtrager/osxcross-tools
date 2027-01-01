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

// The places of the proxies, before that of any node: the owner, the First
// Responder, then the others as the document has their objects.
const int64_t ProxyPlaces = 1000000;
const int64_t OwnerPlace = -2 * ProxyPlaces;

// The groups of the outlets of the NIB of a controller: that to the
// storyboard, those of the controller and then all others. The NIB of a view
// and a XIB have only others.
enum Group { STORYBOARD, OF_CONTROLLER, OTHER };

struct Entry {
  // Outlets by their group and label, actions by their events and then the
  // label. Of equal ones the classes of the source and then of the destination
  // decide, as Interface Builder names them, and then their places in the
  // document.
  Group group;
  int64_t events;
  std::string label;
  std::string sourceClass, destinationClass;
  int64_t source, destination; // places in the document, proxies before them
  resources::Object *connector;
  const document::Node *outside; // the end that a proxy stands for, or null
  bool outsideIsSource;
  // The source is not a view that 'viewPlaces' has.
  bool unplaced;

  // All but the places decides between these.
  bool equalsUpToPlaces(const Entry &other) const {
    return std::tie(group, events, label, sourceClass, destinationClass) ==
           std::tie(other.group, other.events, other.label, other.sourceClass,
                    other.destinationClass);
  }

  bool operator<(const Entry &other) const {
    return std::tie(group, events, label, sourceClass, destinationClass,
                    source, destination) <
           std::tie(other.group, other.events, other.label, other.sourceClass,
                    other.destinationClass, other.source, other.destination);
  }
};

struct Collection {
  const document::Node *source;
  std::string label, className;
  std::vector<resources::Object *> members;
  std::vector<const document::Node *> outside;
};

struct Connections {
  std::vector<Collection> collections;
  // Where in 'collections' the one of a source and a label is.
  std::map<std::pair<const document::Node *, std::string>, size_t> groups;
  std::vector<Entry> outlets, actions;
  // The places of the views in the NIB of a view of a storyboard, else empty.
  std::map<const document::Node *, int64_t> viewPlaces;
};

// Custom classes do not count.
std::string getBuilderClass(const document::Node &node, nib::Builder &builder) {
  if (node.getName() == "placeholder")
    return "IBProxyObject";
  const nib::Element *element = nib::findElement(
      builder.getPass().elements, builder.getPass().elementCount,
      node.getName());
  return std::string("IB") + (element ? element->className : "");
}

// One end of a connection.
struct End {
  resources::Object *object;
  std::string builderClass;
  int64_t place;
  const document::Node *outside; // 'node' if a proxy stands for it, else null
};

End findEnd(const document::Node &node, const Surroundings &surroundings,
            nib::Builder &builder) {
  const auto proxy = surroundings.proxies.find(&node);
  if (proxy == surroundings.proxies.end())
    return End{builder.findObject(node), getBuilderClass(node, builder),
               int64_t(node.getIndex()), nullptr};
  const bool outside = proxy->second.outside;
  const int64_t place = outside ? int64_t(node.getIndex()) : 0;
  return End{proxy->second.object, "IBProxyObject", place - ProxyPlaces,
             outside ? &node : nullptr};
}

// Apple's ibtool has equal connections of the views of a storyboard in this
// order: the root view, then the subviews of one view after the other, each
// time of the view that was met last.
std::map<const document::Node *, int64_t>
placeViews(const document::Node &view) {
  std::map<const document::Node *, int64_t> places{{&view, 0}};
  std::vector<const document::Node *> pending{&view};
  const auto place = [&](const document::Node *node) {
    places.emplace(node, int64_t(places.size()));
    pending.push_back(node);
  };
  while (!pending.empty()) {
    const document::Node *node = pending.back();
    pending.pop_back();
    for (const document::Node *child : node->getChildren())
      if (child->getName() == "subviews")
        for (const document::Node *subview : child->getChildren())
          place(subview);
      else if (child->getKey() == "contentView")
        place(child);
  }
  return places;
}

void readConnection(const Connection &read, const Surroundings &surroundings,
                    nib::Builder &builder, Connections &connections) {
  document::Problems &problems = builder.getPass().problems;
  const document::Node &source = *read.source;
  resources::Graph &graph = builder.getGraph();
  const bool action = read.kind == Connection::ACTION;
  document::Reader entry(*read.node, problems);
  if (!entry.requireID())
    return;
  const std::string label = entry.text(action ? "selector" : "property", "");
  const document::Node *node = entry.reference("destination");
  const End to = node ? findEnd(*node, surroundings, builder)
                      : End{nullptr, std::string(), 0, nullptr};
  resources::Object *destination = to.object;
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
    const auto at = connections.groups.emplace(
        std::make_pair(&source, label), connections.collections.size());
    Collection *group =
        at.second ? nullptr : &connections.collections[at.first->second];
    if (!group) {
      connections.collections.push_back(
          Collection{&source, label, className, {}, {}});
      group = &connections.collections.back();
      if (const document::Node *outside =
              findEnd(source, surroundings, builder).outside)
        group->outside.push_back(outside);
    } else if (group->className != className) {
      entry.refuse("collectionClass");
    }
    group->members.push_back(destination);
    if (to.outside)
      group->outside.push_back(to.outside);
    return;
  }

  const End from = findEnd(source, surroundings, builder);
  const Group group =
      &source == surroundings.controller ? OF_CONTROLLER : OTHER;
  Entry connection{group,
                   0,
                   label,
                   from.builderClass,
                   to.builderClass,
                   from.place,
                   to.place,
                   nullptr,
                   from.outside ? from.outside : to.outside,
                   from.outside != nullptr,
                   false};
  if (!connections.viewPlaces.empty() && !surroundings.proxies.count(&source)) {
    const auto place = connections.viewPlaces.find(&source);
    if (place != connections.viewPlaces.end())
      connection.source = place->second;
    else
      connection.unplaced = true;
  }
  // Without the attribute there are no events in the NIB.
  if (action)
    connection.events = entry.choice("eventType", EventTypes, 0);
  connection.connector = graph.make(
      action ? "UIRuntimeEventConnection" : "UIRuntimeOutletConnection",
      action ? "UIRuntimeEventConnection" : "UIRuntimeOutletConnection");
  connection.connector->setObject("UILabel", graph.text("NSString", label));
  connection.connector->setObject("UISource", from.object);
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
      "UISource",
      findEnd(*collection.source, surroundings, builder).object);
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
Entry makeOwnOutlet(Group group, const char *label,
                    resources::Object &source, const char *sourceClass,
                    int64_t sourcePlace, resources::Object &destination,
                    const std::string &destinationClass,
                    int64_t destinationPlace, resources::Graph &graph) {
  Entry own{group,       0,
            label,       sourceClass,
            destinationClass, sourcePlace,
            destinationPlace, nullptr,
            nullptr,     false,
            false};
  own.connector = graph.make("UIRuntimeOutletConnection",
                             "UIRuntimeOutletConnection");
  own.connector->setObject("UILabel", graph.text("NSString", label));
  own.connector->setObject("UISource", &source);
  own.connector->setObject("UIDestination", &destination);
  return own;
}

// The objects outside of the NIB in the order in which the list first names
// them, which numbers their proxies. Where the order of the list itself
// depends on more than what was measured, two new objects are one too many.
std::vector<const document::Node *>
numberOutside(const Connections &connections, const document::Node &view,
              document::Problems &problems) {
  std::vector<const document::Node *> order;
  std::set<const document::Node *> numbered;
  const auto number = [&](const document::Node *node) {
    if (node && numbered.insert(node).second)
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
  // always number in the order of the list.
  for (const std::vector<Entry> *kind :
       {&connections.outlets, &connections.actions})
    for (size_t first = 0, end = 0; first < kind->size(); first = end) {
      std::set<const document::Node *> added;
      for (end = first;
           end < kind->size() && (*kind)[end].equalsUpToPlaces((*kind)[first]);
           ++end)
        if ((*kind)[end].outside && !numbered.count((*kind)[end].outside))
          added.insert((*kind)[end].outside);
      if (added.size() > 1)
        problems.add(view, "Connections \"" + (*kind)[first].label +
                               "\" that differ only in the object outside of "
                               "the view are not supported.");
      for (size_t i = first; i < end; ++i)
        number((*kind)[i].outside);
    }
  return order;
}

// Of equal connections, Apple's ibtool has first the one whose outside object
// has the lower number. Their places in the document only decide until the
// numbers are known.
void placeByNumber(const std::vector<const document::Node *> &order,
                   Connections &connections) {
  std::map<const document::Node *, int64_t> places;
  for (size_t i = 0; i < order.size(); ++i)
    places[order[i]] = int64_t(i + 1) - ProxyPlaces;
  for (std::vector<Entry> *kind :
       {&connections.outlets, &connections.actions}) {
    for (Entry &entry : *kind)
      if (entry.outside)
        (entry.outsideIsSource ? entry.source : entry.destination) =
            places[entry.outside];
    std::stable_sort(kind->begin(), kind->end());
  }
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

resources::Object *
makeConnections(const std::vector<Connection> &read,
                const Surroundings &surroundings, nib::Builder &builder,
                std::vector<const document::Node *> *outside) {
  resources::Graph &graph = builder.getGraph();
  Connections connections;
  if (surroundings.view) {
    const End to = findEnd(*surroundings.view, surroundings, builder);
    connections.outlets.push_back(makeOwnOutlet(
        OTHER, "view", *surroundings.owner, "IBProxyObject", OwnerPlace,
        *to.object, to.builderClass, to.place, graph));
  }
  if (surroundings.controller) {
    const End to = findEnd(*surroundings.controller, surroundings, builder);
    // The storyboard is a proxy that no connection of the document names.
    connections.outlets.push_back(makeOwnOutlet(
        STORYBOARD, "storyboard", *to.object, to.builderClass.c_str(),
        to.place, *surroundings.storyboard, "IBProxyObject", OwnerPlace,
        graph));
    connections.outlets.push_back(makeOwnOutlet(
        OTHER, "sceneViewController", *surroundings.owner, "IBProxyObject",
        OwnerPlace, *to.object, to.builderClass, to.place, graph));
  }
  if (surroundings.view)
    connections.viewPlaces = placeViews(*surroundings.view);
  std::set<const document::Node *> listed;
  for (const Connection &connection : read) {
    const document::Node &source = *connection.source;
    // A storyboard has connections of every element, also of those that
    // become no object. Those stay unread.
    if (!findEnd(source, surroundings, builder).object) {
      builder.getPass().problems.add(
          *connection.node,
          document::describe(*connection.node) + " is a connection of " +
              document::describe(source) +
              ", which has no object in the NIB.");
      continue;
    }
    // Its list counts as read with it.
    if (listed.insert(&source).second)
      if (const document::Node *list =
              document::Reader(source, builder.getPass().problems)
                  .child("connections", ""))
        document::Reader(*list, builder.getPass().problems);
    readConnection(connection, surroundings, builder, connections);
  }

  for (std::vector<Entry> *kind :
       {&connections.outlets, &connections.actions})
    std::stable_sort(kind->begin(), kind->end());
  if (surroundings.view)
    for (const std::vector<Entry> *kind :
         {&connections.outlets, &connections.actions})
      for (size_t i = 1; i < kind->size(); ++i)
        if (((*kind)[i - 1].unplaced || (*kind)[i].unplaced) &&
            (*kind)[i].equalsUpToPlaces((*kind)[i - 1]))
          builder.getPass().problems.add(
              *surroundings.view,
              "Connections \"" + (*kind)[i].label +
                  "\" of equal objects that are not views are not supported.");
  if (outside) {
    *outside = numberOutside(connections, *surroundings.view,
                             builder.getPass().problems);
    placeByNumber(*outside, connections);
  }

  resources::Object *list = graph.list("NSArray");
  // Apple's ibtool writes several collections in an order that changes from
  // run to run. These follow the document.
  for (const Collection &collection : connections.collections)
    list->append(makeCollection(collection, surroundings, builder));
  for (const std::vector<Entry> *kind :
       {&connections.outlets, &connections.actions})
    for (const Entry &entry : *kind)
      list->append(entry.connector);
  return list;
}

} // namespace uikit
