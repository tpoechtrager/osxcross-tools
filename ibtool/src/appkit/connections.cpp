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
#include <map>
#include <set>
#include <string>
#include <tuple>

#include "nib/localized-text.h"

namespace appkit {

namespace {

// The kinds of connections, in the order of the archive. HELP is a tool tip.
enum Kind { ATTRIBUTE, OUTLET, ACTION, HELP };

struct Connection {
  Kind kind;
  std::string marker; // the text of a tool tip
  // Ids that are numbers come first, by their value; the others by bytes.
  bool named;
  int64_t number;
  std::string source;
  std::string label; // of outlets
  resources::Object *connector;

  bool operator<(const Connection &other) const {
    return std::tie(kind, marker, named, number, source, label) <
           std::tie(other.kind, other.marker, other.named, other.number,
                    other.source, other.label);
  }
};

void setSource(Connection &connection, const std::string &id) {
  connection.named = !document::parseInteger(id, connection.number);
  if (connection.named)
    connection.number = 0;
  connection.source = id;
}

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
  resources::Object *connector =
      graph.make("NSNibOutletConnector", "NSNibOutletConnector");
  connector->setObject("NSSource", builder.getObject(source));
  connector->setObject("NSDestination", destination);
  connector->setObject("NSLabel", graph.text("NSString", label));
  connector->setObject("NSChildControllerCreationSelectorName", nullptr);
  return connector;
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
  resources::Object *connector =
      graph.make("NSNibControlConnector", "NSNibControlConnector");
  connector->setObject("NSSource", builder.getObject(source));
  if (destination)
    connector->setObject("NSDestination", destination);
  connector->setObject("NSLabel", graph.text("NSString", selector));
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
  Connection connection{HELP, text, false, 0, "", "", connector};
  setSource(connection, source.getID());
  connections.push_back(connection);
}

// The options whose text is translated, and the names of their translations.
const struct {
  const char *option, *name;
} TranslatedOptions[] = {
    {"NSDisplayPattern", "ibShadowedDisplayPattern"},
    {"NSMultipleValuesPlaceholder", "ibShadowedMultipleValuesPlaceholder"},
    {"NSNoSelectionPlaceholder", "ibShadowedNoSelectionPlaceholder"},
    {"NSNotApplicablePlaceholder", "ibShadowedNotApplicablePlaceholder"},
    {"NSNullPlaceholder", "ibShadowedIsNilPlaceholder"},
};

resources::Object *makeOptionText(const document::Node &binding,
                                  const std::string &key,
                                  const std::string &text,
                                  nib::Builder &builder) {
  for (const auto &entry : TranslatedOptions)
    if (key == entry.option && !text.empty())
      return nib::makeLocalizedText(builder, binding, entry.name, text);
  return builder.getGraph().text("NSString", text);
}

// The dictionary of the options of a binding. Apple's ibtool sorts its keys.
resources::Object *readOptions(const document::Node &dictionary,
                               const document::Node &binding,
                               nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  resources::Graph &graph = builder.getGraph();
  document::Reader reader(dictionary, problems);
  std::map<std::string, resources::Object *> options;
  for (const document::Node *child : dictionary.getChildren()) {
    const std::string &type = child->getName();
    if (type != "bool" && type != "integer" && type != "real" &&
        type != "string")
      continue; // reported as unread
    document::Reader option(*child, problems);
    const std::string key = child->getKey();
    option.text("key", "");
    resources::Object *value = nullptr;
    if (type == "bool")
      value = graph.boolean(option.flag("value", false));
    else if (type == "integer")
      value = graph.integer(option.integer("value", 0));
    else if (type == "real")
      value = graph.real(option.number("value", 0));
    else
      value = makeOptionText(binding, key, option.content(), builder);
    if (key.empty() || !options.emplace(key, value).second)
      option.refuseElement("needs a key of its own");
  }
  resources::Object *result = graph.dictionary("NSDictionary");
  for (const auto &option : options)
    result->append(graph.text("NSString", option.first), option.second);
  return result;
}

struct Binding {
  std::string name, id;
  const document::Node *previous; // the binding it follows, or null
  resources::Object *connector;
};

// Reads one <binding>. 'connector' of the result is null for a bad one.
Binding readBinding(document::Reader &reader, const document::Node &source,
                    nib::Builder &builder) {
  const document::Node &own = reader.getNode();
  resources::Graph &graph = builder.getGraph();
  Binding binding{reader.text("name", ""), "", nullptr, nullptr};
  const std::string path = reader.text("keyPath", "");
  const document::Node *node = reader.reference("destination");
  resources::Object *destination =
      node ? builder.getObject(*node) : nullptr;
  if (binding.name.empty() || path.empty() || !destination) {
    reader.refuseElement("needs a name, a key path and a destination that "
                         "is an object of the document");
    return binding;
  }
  if (reader.has("previousBinding"))
    binding.previous = reader.reference("previousBinding");
  resources::Object *connector =
      graph.make("NSNibBindingConnector", "NSNibBindingConnector");
  connector->setObject("NSSource", builder.getObject(source));
  connector->setObject("NSDestination", destination);
  connector->setObject(
      "NSLabel", graph.text("NSString", binding.name + ": " + path));
  connector->setObject("NSBinding", graph.text("NSString", binding.name));
  connector->setObject("NSKeyPath", graph.text("NSString", path));
  connector->setInteger("NSNibBindingConnectorVersion", 2);
  if (const document::Node *options = reader.child("dictionary", "options"))
    connector->setObject("NSOptions", readOptions(*options, own, builder));
  binding.connector = connector;
  return binding;
}

// The connectors of the bindings of one object, in the order of the archive:
// the bindings that no other one follows by their names, descending, each
// after the ones that it follows.
std::vector<resources::Object *> orderBindings(std::vector<Binding> &bindings,
                                               const document::Node &source,
                                               nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  std::sort(bindings.begin(), bindings.end(),
            [](const Binding &a, const Binding &b) { return a.name > b.name; });
  // Where the binding that each one follows is. Apple's ibtool orders the
  // connections differently from deployment 15.0 for one of another object.
  std::map<std::string, size_t> byID;
  for (size_t i = 0; i < bindings.size(); ++i)
    byID[bindings[i].id] = i;
  std::vector<int> followers(bindings.size(), 0);
  std::vector<size_t> previous(bindings.size(), bindings.size());
  for (size_t i = 0; i < bindings.size(); ++i) {
    if (i && bindings[i].name == bindings[i - 1].name)
      problems.add(source, document::describe(source) +
                               " with two bindings of one name is not "
                               "supported.");
    if (!bindings[i].previous)
      continue;
    const auto found = byID.find(bindings[i].previous->getID());
    if (found == byID.end()) {
      problems.add(source, document::describe(source) +
                               " with a previous binding of another object is "
                               "not supported.");
      continue;
    }
    previous[i] = found->second;
    ++followers[found->second];
  }

  std::vector<resources::Object *> result;
  for (size_t i = 0; i < bindings.size(); ++i) {
    if (followers[i])
      continue;
    std::vector<resources::Object *> chain;
    for (size_t at = i; at < bindings.size() && chain.size() < bindings.size();
         at = previous[at]) {
      chain.push_back(bindings[at].connector);
      if (previous[at] < bindings.size())
        bindings[at].connector->setObject("NSPreviousConnector",
                                          bindings[previous[at]].connector);
      if (previous[at] < bindings.size() && followers[previous[at]] > 1)
        problems.add(source, document::describe(source) +
                                 " with two bindings after one is not "
                                 "supported.");
    }
    result.insert(result.end(), chain.rbegin(), chain.rend());
  }
  // Bindings that follow each other in a circle are in no chain.
  if (result.size() != bindings.size())
    problems.add(source, document::describe(source) +
                             " with these previous bindings is not "
                             "supported.");
  return result;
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
  bool hasAction = false;
  std::set<std::string> properties;
  document::Reader reader(*list, problems);
  std::vector<Binding> bindings;
  for (const document::Node *child : list->getChildren()) {
    if (child->getName() == "binding") {
      document::Reader entry(*child, problems);
      if (!entry.requireID())
        continue;
      Binding binding = readBinding(entry, source, builder);
      binding.id = child->getID();
      if (binding.connector)
        bindings.push_back(binding);
      continue;
    }
    const bool action = child->getName() == "action";
    if (!action && child->getName() != "outlet")
      continue;
    document::Reader entry(*child, problems);
    // Apple's ibtool drops one without an id.
    if (!entry.requireID())
      continue;
    Connection connection{action ? ACTION : OUTLET, "", false, 0, "", "",
                          nullptr};
    setSource(connection, source.getID());
    connection.connector =
        action ? makeAction(entry, source, firstResponder, builder)
               : makeOutlet(entry, source, connection.label, builder);
    if (!connection.connector)
      continue;
    if (action ? hasAction : !properties.insert(connection.label).second)
      entry.refuseElement("is a second " +
                          (action ? std::string("action")
                                  : "outlet \"" + connection.label + "\"") +
                          " of one object, which is not supported");
    hasAction = hasAction || action;
    connections.push_back(connection);
  }
  if (bindings.empty())
    return;
  BoundObject object{{OUTLET, "", false, 0, "", "", nullptr},
                     orderBindings(bindings, source, builder)};
  setSource(object.source, source.getID());
  bound.push_back(object);
}

} // unnamed namespace

std::vector<resources::Object *>
makeConnectors(nib::Builder &builder, const document::Node *firstResponder) {
  std::vector<Connection> connections;
  for (const nib::Generated &generated : builder.getAttributeConnectors()) {
    Connection connection{ATTRIBUTE, "", false, 0, "", "",
                          generated.connector};
    setSource(connection, generated.source->getID());
    connections.push_back(connection);
  }
  std::vector<BoundObject> bound;
  for (const document::Node *node : builder.getNodes()) {
    readConnections(*node, firstResponder, connections, bound, builder);
    readToolTip(*node, connections, builder);
  }
  std::stable_sort(connections.begin(), connections.end());

  std::vector<resources::Object *> connectors;
  for (const Connection &connection : connections)
    connectors.push_back(connection.connector);
  // Bindings come last, by their objects in the opposite order of the others.
  std::stable_sort(bound.begin(), bound.end(),
                   [](const BoundObject &a, const BoundObject &b) {
                     return b.source < a.source;
                   });
  for (const BoundObject &object : bound)
    connectors.insert(connectors.end(), object.connectors.begin(),
                      object.connectors.end());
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
