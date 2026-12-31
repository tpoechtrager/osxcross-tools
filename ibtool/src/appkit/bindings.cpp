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

// NSNibBindingConnector: reading the <binding>s of an object and their order.

#include "appkit/bindings.h"

#include <algorithm>
#include <map>
#include <string>

#include "nib/localized-text.h"

namespace appkit {

namespace {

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

// Orders the bindings by their names, descending, each after the one that it
// follows. Sets NSPreviousConnector only if all of them form chains.
std::vector<resources::Object *> orderBindings(std::vector<Binding> &bindings,
                                               const document::Node &source,
                                               nib::Builder &builder) {
  const auto refuse = [&](const char *what) {
    builder.getPass().problems.add(source, document::describe(source) + " " +
                                               what + " is not supported.");
    return std::vector<resources::Object *>();
  };
  std::sort(bindings.begin(), bindings.end(),
            [](const Binding &a, const Binding &b) { return a.name > b.name; });
  // Apple's ibtool orders the connections differently from deployment 15.0
  // for a previous binding of another object.
  const size_t none = bindings.size();
  std::map<std::string, size_t> byID;
  for (size_t i = 0; i < bindings.size(); ++i)
    byID[bindings[i].id] = i;
  std::vector<size_t> previous(bindings.size(), none);
  std::vector<bool> followed(bindings.size());
  for (size_t i = 0; i < bindings.size(); ++i) {
    if (i && bindings[i].name == bindings[i - 1].name)
      return refuse("with two bindings of one name");
    if (!bindings[i].previous)
      continue;
    const auto found = byID.find(bindings[i].previous->getID());
    if (found == byID.end())
      return refuse("with a previous binding of another object");
    if (followed[found->second])
      return refuse("with two bindings after one");
    previous[i] = found->second;
    followed[found->second] = true;
  }

  // With at most one follower each, the chains from the bindings that no
  // other one follows do not meet. Circles are in none.
  std::vector<resources::Object *> result;
  std::vector<size_t> chain;
  for (size_t i = 0; i < bindings.size(); ++i) {
    if (followed[i])
      continue;
    chain.clear();
    for (size_t at = i; at != none; at = previous[at])
      chain.push_back(at);
    for (size_t at = chain.size(); at--;)
      result.push_back(bindings[chain[at]].connector);
  }
  if (result.size() != bindings.size())
    return refuse("with these previous bindings");
  for (size_t i = 0; i < bindings.size(); ++i)
    if (previous[i] != none)
      bindings[i].connector->setObject("NSPreviousConnector",
                                       bindings[previous[i]].connector);
  return result;
}

} // unnamed namespace

std::vector<resources::Object *>
makeBindings(const std::vector<const document::Node *> &nodes,
             const document::Node &source, nib::Builder &builder) {
  std::vector<Binding> bindings;
  for (const document::Node *node : nodes) {
    document::Reader entry(*node, builder.getPass().problems);
    if (!entry.requireID())
      continue;
    Binding binding = readBinding(entry, source, builder);
    binding.id = node->getID();
    if (binding.connector)
      bindings.push_back(binding);
  }
  return orderBindings(bindings, source, builder);
}

} // namespace appkit
