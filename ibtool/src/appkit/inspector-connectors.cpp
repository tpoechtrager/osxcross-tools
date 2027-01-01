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

#include "appkit/inspector-connectors.h"

#include <algorithm>
#include <set>
#include <string>
#include <tuple>

#include "appkit/connections.h"
#include "nib/localized-text.h"

namespace appkit {

namespace {

// The elements that both were measured on.
bool isMeasured(const document::Node &node) {
  static const char *const Names[] = {
      "button", "buttonCell", "customView", "imageView", "menu",
      "menuItem", "textField", "textFieldCell", "view", "window"};
  for (const char *name : Names)
    if (node.getName() == name)
      return true;
  return false;
}

// The child 'element' of 'node', or null. It is refused where it was not
// measured and in a storyboard.
const document::Node *findChild(const document::Node &node,
                                  const char *element, nib::Builder &builder) {
  document::Reader reader(node, builder.getPass().problems);
  const document::Node *found = reader.child(element, "");
  if (found && builder.getPass().head.storyboard)
    document::Reader(*found, builder.getPass().problems)
        .refuseElement("is not supported in storyboards of macOS");
  return found;
}

// The value of a <userDefinedRuntimeAttribute>: a boolean or a text. Null,
// with a problem, for others.
resources::Object *makeValue(document::Reader &entry, nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const std::string type = entry.text("type", "");
  if (type == "boolean") {
    if (!entry.has("value"))
      entry.refuseElement("without a value is not supported");
    return graph.boolean(entry.flag("value", false));
  }
  if (type != "string") {
    entry.refuseElement("of this type is not supported for macOS");
    return nullptr;
  }
  const char *className = "NSString";
  std::string text;
  if (const document::Node *child = entry.child("mutableString", "value")) {
    className = "NSMutableString";
    text = document::Reader(*child, builder.getPass().problems).content();
  } else {
    text = entry.string("value", "");
  }
  // An empty one is not measured.
  if (text.empty()) {
    entry.refuseElement("without a text is not supported");
    return nullptr;
  }
  return graph.text(className, text);
}

} // unnamed namespace

void addRuntimeAttributeConnector(const document::Node &node,
                                  resources::Object &object,
                                  resources::Object &values,
                                  resources::Object &paths,
                                  nib::Builder &builder) {
  // Their place among the connections of a storyboard is not known.
  if (builder.getPass().head.storyboard)
    document::Reader(node, builder.getPass().problems)
        .refuseElement("needs runtime attributes, which are not supported in "
                       "storyboards of macOS");
  resources::Object *connector = builder.getGraph().make(
      "NSIBUserDefinedRuntimeAttributesConnector",
      "NSIBUserDefinedRuntimeAttributesConnector");
  connector->setObject("NSObject", &object);
  connector->setObject("NSValues", &values);
  connector->setObject("NSKeyPaths", &paths);
  builder.getAttributeConnectors().push_back({&node, 0, connector});
}

void readRuntimeAttributes(nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  document::Problems &problems = builder.getPass().problems;

  for (const document::Node *node : builder.getNodes()) {
    if (!isMeasured(*node))
      continue;
    const document::Node *list =
        findChild(*node, "userDefinedRuntimeAttributes", builder);
    if (!list)
      continue;
    document::Reader whole(*list, problems);

    resources::Object *values = graph.list("NSArray");
    resources::Object *paths = graph.list("NSArray");
    std::set<std::string> seen;
    for (const document::Node *child : list->getChildren()) {
      if (child->getName() != "userDefinedRuntimeAttribute")
        continue;
      document::Reader entry(*child, problems);
      const std::string path = entry.text("keyPath", "");
      if (path.empty() || !seen.insert(path).second)
        entry.refuseElement("needs a key path that no other one has");
      resources::Object *value = makeValue(entry, builder);
      if (!value)
        continue;
      values->append(value);
      paths->append(graph.text("NSString", path));
    }
    if (seen.empty()) {
      whole.refuseElement("without attributes is not supported");
      continue;
    }

    addRuntimeAttributeConnector(*node, *builder.getObject(*node), *values,
                                 *paths, builder);
  }
}

std::vector<resources::Object *>
makeAccessibilityConnectors(nib::Builder &builder) {
  struct Text {
    const char *attribute, *type, *translation;
  };
  // In the order of the archive, which is that of the types.
  static const Text Texts[] = {
      {"description", "AXDescription", "ibExternalAccessibilityDescription"},
      {"help", "AXHelp", "ibExternalAccessibilityHelp"},
      {"identifier", "AXIdentifier", nullptr}};
  const size_t count = sizeof(Texts) / sizeof(*Texts);

  struct Entry {
    size_t type;
    IDOrder id;
    resources::Object *connector;
  };
  std::vector<Entry> entries;
  resources::Graph &graph = builder.getGraph();

  for (const document::Node *node : builder.getNodes()) {
    if (!isMeasured(*node) && node->getName() != "tableView" &&
        node->getName() != "outlineView")
      continue;
    const document::Node *element =
        findChild(*node, "accessibility", builder);
    if (!element)
      continue;
    document::Reader reader(*element, builder.getPass().problems);
    for (size_t type = 0; type < count; ++type) {
      const Text &text = Texts[type];
      if (!reader.has(text.attribute) &&
          !reader.child("string", text.attribute))
        continue;
      const std::string value = reader.string(text.attribute, "");
      // An empty one is not measured.
      if (value.empty()) {
        reader.refuse(text.attribute);
        continue;
      }
      resources::Object *connector =
          graph.make("NSNibAXAttributeConnector", "NSNibAXAttributeConnector");
      connector->setObject("AXDestinationArchiveKey",
                           builder.getObject(*node));
      connector->setObject("AXAttributeTypeArchiveKey",
                           graph.text("NSMutableString", text.type));
      connector->setObject(
          "AXAttributeValueArchiveKey",
          text.translation
              ? nib::makeLocalizedText(builder, *node, text.translation, value)
              : graph.text("NSString", value));
      entries.push_back({type, getIDOrder(node->getID()), connector});
    }
  }
  std::stable_sort(entries.begin(), entries.end(),
                   [](const Entry &a, const Entry &b) {
                     return std::tie(a.type, a.id) < std::tie(b.type, b.id);
                   });

  std::vector<resources::Object *> connectors;
  for (const Entry &entry : entries)
    connectors.push_back(entry.connector);
  return connectors;
}

void refuseInspectorElements(nib::Builder &builder) {
  for (const document::Node *node : builder.getNodes())
    for (const document::Node *child : node->getChildren())
      if (child->getName() == "userDefinedRuntimeAttributes" ||
          child->getName() == "accessibility")
        document::Reader(*child, builder.getPass().problems)
            .refuseElement("in a view of a table or collection view is not "
                           "supported");
}

} // namespace appkit
