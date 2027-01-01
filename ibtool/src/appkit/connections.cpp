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

#include "appkit/connections.h"

#include <algorithm>
#include <set>
#include <string>
#include <tuple>

#include "appkit/bindings.h"
#include "appkit/inspector-connectors.h"
#include "nib/localized-text.h"

namespace appkit {

namespace {

// The kinds of connections, in the order of the archive. HELP is a tool tip,
// DOUBLE_ACTION that of a table.
enum Kind { ATTRIBUTE, OUTLET, ACTION, HELP, DOUBLE_ACTION };

struct Connection {
  Kind kind;
  std::string marker; // the text of a tool tip
  IDOrder source;
  std::string label; // of outlets
  resources::Object *connector;

  bool operator<(const Connection &other) const {
    return std::tie(kind, marker, source, label) <
           std::tie(other.kind, other.marker, other.source, other.label);
  }
};

resources::Object *makeOutlet(document::Reader &reader,
                              const document::Node &source,
                              std::string &label, nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  label = reader.text("property", "");
  const document::Node *node = reader.reference("destination");
  resources::Object *destination =
      node ? builder.getObject(*node) : nullptr;
  if (label.empty() || !destination) {
    reader.refuseElement("needs a property and a destination that is an "
                         "object of the document");
    return nullptr;
  }
  return makeOutletConnector(graph, builder.getObject(source), destination,
                             label);
}

resources::Object *makeAction(document::Reader &reader,
                              const document::Node &source,
                              const document::Node *firstResponder,
                              nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const nib::Element *element = nib::findElement(
      builder.getPass().elements, builder.getPass().elementCount,
      source.getName());
  if (!element || !(element->roles & nib::SendsActions)) {
    reader.refuseElement("of this element is not supported");
    return nullptr;
  }
  const std::string selector = reader.text("selector", "");
  const document::Node *node = reader.reference("target");
  resources::Object *destination =
      node && node != firstResponder ? builder.getObject(*node) : nullptr;
  if (selector.empty() || !node || (node != firstResponder && !destination)) {
    reader.refuseElement("needs a selector and a target that is an object of "
                         "the document");
    return nullptr;
  }
  // The trigger of a table's second action; measured for tables and outline
  // views of XIBs.
  const std::string trigger = reader.text("trigger", "");
  if (!trigger.empty() &&
      (trigger != "doubleAction" || builder.getPass().head.storyboard ||
       (source.getName() != "tableView" && source.getName() != "outlineView")))
    reader.refuse("trigger");
  const char *const type = trigger.empty() ? "NSNibControlConnector"
                                           : "NSNibAuxiliaryActionConnector";
  resources::Object *connector = graph.make(type, type);
  connector->setObject("NSSource", builder.getObject(source));
  if (destination)
    connector->setObject("NSDestination", destination);
  connector->setObject("NSLabel", graph.text("NSString", selector));
  if (!trigger.empty())
    connector->setObject("NSTrigger", graph.text("NSString", trigger));
  return connector;
}

// The tool tip is an attribute of the element or, with line breaks, its
// <string>.
void readToolTip(const document::Node &source,
                 std::vector<Connection> &connections, nib::Builder &builder) {
  const nib::Element *element = nib::findElement(
      builder.getPass().elements, builder.getPass().elementCount,
      source.getName());
  if (!element || !(element->roles & nib::HasToolTip))
    return;
  document::Reader reader(source, builder.getPass().problems);
  if (!reader.has("toolTip") && !reader.child("string", "toolTip"))
    return;
  const std::string text = reader.string("toolTip", "");
  // An empty one is not measured.
  if (text.empty()) {
    reader.refuse("toolTip");
    return;
  }
  resources::Graph &graph = builder.getGraph();
  resources::Object *connector =
      graph.make("NSIBHelpConnector", "NSIBHelpConnector");
  connector->setObject("NSDestination", builder.getObject(source));
  connector->setObject("NSFile",
                       graph.text("NSString", "NSToolTipHelpKey"));
  connector->setObject("NSMarker",
                       nib::makeLocalizedText(builder, source,
                                              "ibShadowedToolTip", text));
  connections.push_back(
      {HELP, text, getIDOrder(source.getID()), "", connector});
}

// The bindings of one object.
struct BoundObject {
  Connection source; // for the order of the objects
  std::vector<resources::Object *> connectors;
};

void readConnections(const document::Node &source,
                     const document::Node *firstResponder,
                     std::vector<Connection> &connections,
                     std::vector<BoundObject> &bound, nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  const document::Node *list =
      document::Reader(source, problems).child("connections", "");
  if (!list)
    return;

  // Apple's tool keeps only the last action of an object and the last outlet
  // of a property.
  bool hasAction = false, hasDoubleAction = false;
  std::set<std::string> properties;
  document::Reader reader(*list, problems);
  std::vector<const document::Node *> bindings;
  for (const document::Node *child : list->getChildren()) {
    if (child->getName() == "binding") {
      bindings.push_back(child);
      continue;
    }
    const bool action = child->getName() == "action";
    if (!action && child->getName() != "outlet")
      continue;
    document::Reader entry(*child, problems);
    // Apple's ibtool drops one without an id.
    if (!entry.requireID())
      continue;
    const bool twice = action && document::findValue(*child, "trigger");
    Connection connection{twice    ? DOUBLE_ACTION
                          : action ? ACTION
                                   : OUTLET,
                          "", getIDOrder(source.getID()), "", nullptr};
    connection.connector =
        action ? makeAction(entry, source, firstResponder, builder)
               : makeOutlet(entry, source, connection.label, builder);
    if (!connection.connector)
      continue;
    bool &had = twice ? hasDoubleAction : hasAction;
    if (action ? had : !properties.insert(connection.label).second)
      entry.refuseElement("is a second " +
                          (action ? std::string("action")
                                  : "outlet \"" + connection.label + "\"") +
                          " of one object, which is not supported");
    had = had || action;
    connections.push_back(connection);
  }
  if (bindings.empty())
    return;
  bound.push_back(
      {{OUTLET, "", getIDOrder(source.getID()), "", nullptr},
       makeBindings(bindings, source, builder)});
}

} // unnamed namespace

resources::Object *makeOutletConnector(resources::Graph &graph,
                                       resources::Object *source,
                                       resources::Object *destination,
                                       const std::string &label) {
  resources::Object *connector =
      graph.make("NSNibOutletConnector", "NSNibOutletConnector");
  connector->setObject("NSSource", source);
  connector->setObject("NSDestination", destination);
  connector->setObject("NSLabel", graph.text("NSString", label));
  connector->setObject("NSChildControllerCreationSelectorName", nullptr);
  return connector;
}

IDOrder getIDOrder(const std::string &id) {
  int64_t number = 0;
  if (document::parseInteger(id, number))
    return {false, {number, id}};
  return {true, {0, id}};
}

std::vector<resources::Object *>
makeConnectors(nib::Builder &builder, const document::Node *firstResponder,
               size_t &bindings) {
  std::vector<Connection> connections;
  readRuntimeAttributes(builder);
  for (const nib::Generated &generated : builder.getAttributeConnectors()) {
    connections.push_back({ATTRIBUTE, "",
                           getIDOrder(generated.source->getID()), "",
                           generated.connector});
  }
  std::vector<BoundObject> bound;
  for (const document::Node *node : builder.getNodes()) {
    readConnections(*node, firstResponder, connections, bound, builder);
    readToolTip(*node, connections, builder);
  }
  std::stable_sort(connections.begin(), connections.end());

  std::vector<resources::Object *> connectors;
  size_t doubleActions = 0; // the last of the sorted connections
  for (const Connection &connection : connections) {
    connectors.push_back(connection.connector);
    doubleActions += connection.kind == DOUBLE_ACTION;
  }
  // Bindings come last, by their objects in the opposite order of the others.
  std::stable_sort(bound.begin(), bound.end(),
                   [](const BoundObject &a, const BoundObject &b) {
                     return b.source < a.source;
                   });
  const size_t others = connectors.size();
  for (const BoundObject &object : bound)
    connectors.insert(connectors.end(), object.connectors.begin(),
                      object.connectors.end());
  bindings = connectors.size() - others + doubleActions;
  return connectors;
}

std::vector<resources::Object *> makeEarlyConnectors(nib::Builder &builder) {
  std::vector<nib::Generated> &generated = builder.getEarlyConnectors();
  std::sort(generated.begin(), generated.end(),
            [](const nib::Generated &a, const nib::Generated &b) {
              return a.priority != b.priority
                         ? a.priority > b.priority
                         : a.source->getIndex() < b.source->getIndex();
            });
  std::vector<resources::Object *> connectors;
  for (const nib::Generated &connector : generated)
    connectors.push_back(connector.connector);
  return connectors;
}

} // namespace appkit
