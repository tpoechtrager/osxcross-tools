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

#include "nib/builder.h"

#include <algorithm>

namespace nib {

resources::Object *makePlain(document::Reader &reader, const Element &element,
                             Builder &builder) {
  if (reader.has("customClass")) {
    reader.text("customClass", "");
    reader.refuseElement("cannot have a custom class");
  }
  return builder.getGraph().make(element.className, element.className);
}

Builder::Builder(const Pass &pass, const Part &part)
    : pass(pass), part(part), graph(pass.rules) {}

bool Builder::contains(const document::Node &node) const {
  const auto has = [](const std::vector<const document::Node *> &nodes,
                      const document::Node *node) {
    return std::find(nodes.begin(), nodes.end(), node) != nodes.end();
  };
  // The nearest of the two decides: an excluded subtree can have a root of
  // its own NIB.
  for (const document::Node *at = &node; at; at = at->getParent()) {
    if (has(part.roots, at))
      return true;
    if (has(part.excluded, at))
      return false;
  }
  return false;
}

Builder::Entry *Builder::getEntry(const document::Node &node) {
  const auto at = entries.find(node.getIndex());
  if (at != entries.end())
    return &at->second;
  if (!contains(node))
    return nullptr;

  const Element *element = pass.elements;
  const Element *const end = element + pass.elementCount;
  while (element != end && node.getName() != element->name)
    ++element;
  if (element == end)
    return nullptr;

  Entry &entry = entries[node.getIndex()];
  entry = Entry{&node, element, nullptr, false};
  document::Reader reader(node, pass.problems);
  if (!reader.requireID())
    return &entry;
  entry.object = element->create(reader, *element, *this);
  return &entry;
}

resources::Object *Builder::getObject(const document::Node &node) {
  const Entry *entry = getEntry(node);
  return entry ? entry->object : nullptr;
}

resources::Object *Builder::findObject(const document::Node &node) const {
  const auto at = entries.find(node.getIndex());
  return at == entries.end() ? nullptr : at->second.object;
}

resources::Object *Builder::getParent(const document::Node &node) const {
  const auto at = parents.find(node.getIndex());
  return at == parents.end() ? nullptr : at->second;
}

resources::Object *Builder::compile(const document::Node &node) {
  Entry *entry = getEntry(node);
  if (!entry && contains(node))
    pass.problems.add(node,
                      document::describe(node) + " is not supported.");
  if (!entry || !entry->object)
    return nullptr;
  if (!entry->filled) {
    entry->filled = true;
    document::Reader reader(node, pass.problems);
    // Whether the editor lets the translation change the object; both give
    // the same output.
    const document::Choice access[] = {
        {"none", 0}, {"localizable", 1}, {nullptr, 0}};
    reader.choice("propertyAccessControl", access, 0);
    if (entry->element->fill) {
      entry->element->fill(reader, *entry->object, *this);
    }
  }
  return entry->object;
}

std::vector<const document::Node *> Builder::getNodes() const {
  std::vector<const document::Node *> nodes;
  for (const auto &entry : entries)
    if (entry.second.object)
      nodes.push_back(entry.second.node);
  return nodes;
}

bool Builder::finish(const resources::Object &root, util::Bytes &data) {
  for (const auto &entry : entries)
    if (entry.second.object && !entry.second.filled)
      pass.problems.add(*entry.second.node,
                        document::describe(*entry.second.node) +
                            " is used where it cannot be compiled.");
  if (!pass.problems.empty())
    return false;

  std::string error;
  if (!resources::encodeNib(graph, root, pass.variant, data, error)) {
    pass.problems.add("Internal error: " + error + ".");
    return false;
  }
  return true;
}

} // namespace nib
