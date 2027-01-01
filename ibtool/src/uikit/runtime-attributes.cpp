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

#include "uikit/runtime-attributes.h"

#include <algorithm>
#include <map>
#include <string>
#include <utility>

#include "shared/values.h"
#include "uikit/colors.h"

namespace uikit {

namespace {

// "{1.5, -2}".
std::string formatPair(double a, double b) {
  return "{" + shared::formatNumber(a) + ", " + shared::formatNumber(b) +
         "}";
}

// formatPair() of the two attributes of 'reader', which have to be there.
std::string readPair(document::Reader &reader, const char *first,
                     const char *second) {
  if (!reader.has(first) || !reader.has(second))
    reader.refuseElement("needs \"" + std::string(first) + "\" and \"" +
                         second + "\"");
  const double a = reader.number(first, 0);
  const double b = reader.number(second, 0);
  return formatPair(a, b);
}

// The NSValue of a point (1), a size (2) or a rectangle (3).
resources::Object *makeValue(int special, const std::string &text,
                             nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const char *key = special == 1   ? "NS.pointval"
                    : special == 2 ? "NS.sizeval"
                                   : "NS.rectval";
  resources::Object *value = graph.make("NSValue", "NSValue");
  value->setInteger("NS.special", special);
  value->setObject(key, graph.text("NSString", text));
  return value;
}

// The NSValue of <point>, <size> or <rect>; 'special' says which.
resources::Object *makeGeometry(document::Reader &reader, int special,
                                nib::Builder &builder) {
  std::string text = special == 2 ? readPair(reader, "width", "height")
                                  : readPair(reader, "x", "y");
  if (special == 3)
    text = "{" + text + ", " + readPair(reader, "width", "height") + "}";
  return makeValue(special, text, builder);
}

// Apple's ibtool gives every switch its frame as a runtime attribute.
resources::Object *makeFramePair(const document::Node &view,
                                 nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const nib::Rect *frame = builder.getPass().frames.find(view);
  if (!frame)
    return nullptr;
  resources::Object *pair =
      graph.make("UINibKeyValuePair", "UINibKeyValuePair");
  pair->setObject("UIObject", builder.getObject(view));
  pair->setObject("UIValue",
                  makeValue(3,
                            "{" + formatPair(frame->x, frame->y) + ", " +
                                formatPair(frame->width, frame->height) + "}",
                            builder));
  pair->setObject("UIKeyPath", graph.text("NSString", "frame"));
  return pair;
}

// The object for UIValue. False, with a problem, without one; "nil" is null.
bool readValue(document::Reader &reader, nib::Builder &builder,
               resources::Object *&value) {
  resources::Graph &graph = builder.getGraph();
  document::Problems &problems = builder.getPass().problems;
  const std::string type = reader.text("type", "");
  value = nullptr;
  if (type == "nil")
    return true;
  if (type == "boolean") {
    const std::string text = reader.text("value", "");
    if (text == "YES" || text == "NO") {
      // Apple's ibtool writes it as an integer.
      value = graph.integer(text == "YES");
      return true;
    }
    reader.refuse("value");
    return false;
  }
  if (type == "number") {
    if (const document::Node *node = reader.child("integer", "value")) {
      document::Reader number(*node, problems);
      if (number.has("value"))
        value = graph.integer(number.integer("value", 0));
    } else if (const document::Node *real = reader.child("real", "value")) {
      document::Reader number(*real, problems);
      if (number.has("value"))
        value = graph.real(number.number("value", 0));
    }
  } else if (type == "string") {
    // Without a value the string is empty.
    if (reader.has("value") || !reader.getNode().getChildren().empty())
      value = graph.text("NSString", reader.string("value", ""));
    else
      value = graph.text("NSString", "");
  } else if (type == "color") {
    if (const document::Node *node = reader.child("color", "value"))
      value = makeForegroundColor(*node, builder);
  } else if (type == "point" || type == "size" || type == "rect") {
    if (const document::Node *node = reader.child(type.c_str(), "value")) {
      document::Reader geometry(*node, problems);
      value = makeGeometry(
          geometry, type == "point" ? 1 : type == "size" ? 2 : 3, builder);
    }
  }
  if (!value)
    reader.refuseElement("has a type or a value that is not supported");
  return value != nullptr;
}

} // unnamed namespace

resources::Object *
makeKeyValuePairs(const std::vector<resources::Object *> &listed,
                  nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  document::Problems &problems = builder.getPass().problems;
  // Apple's ibtool orders the objects by their position in the list, counted
  // from 1 and compared as text: 10 comes before 3.
  std::map<const resources::Object *, size_t> positions;
  for (size_t i = 0; i < listed.size(); ++i)
    positions.emplace(listed[i], i + 1);
  std::vector<std::pair<std::string, const document::Node *>> objects;
  for (const document::Node *node : builder.getNodes()) {
    const nib::Element *element = nib::findElement(
        builder.getPass().elements, builder.getPass().elementCount,
        node->getName());
    if (!element || !(element->roles & nib::IsView))
      continue;
    const auto at = positions.find(builder.findObject(*node));
    if (at != positions.end())
      objects.emplace_back(std::to_string(at->second), node);
  }
  std::sort(objects.begin(), objects.end());

  resources::Object *pairs = graph.list("NSArray");
  for (const auto &object : objects) {
    // It comes before those of the document.
    if (object.second->getName() == "switch")
      if (resources::Object *pair = makeFramePair(*object.second, builder))
        pairs->append(pair);
    const document::Node *list =
        document::Reader(*object.second, problems)
            .child("userDefinedRuntimeAttributes", "");
    if (!list)
      continue;
    document::Reader all(*list, problems);
    for (const document::Node *child : list->getChildren()) {
      if (child->getName() != "userDefinedRuntimeAttribute")
        continue;
      document::Reader entry(*child, problems);
      const std::string path = entry.text("keyPath", "");
      resources::Object *value = nullptr;
      if (path.empty())
        entry.refuse("keyPath");
      if (path.empty() || !readValue(entry, builder, value))
        continue;
      resources::Object *pair =
          graph.make("UINibKeyValuePair", "UINibKeyValuePair");
      pair->setObject("UIObject", builder.getObject(*object.second));
      pair->setObject("UIValue", value);
      pair->setObject("UIKeyPath", graph.text("NSString", path));
      pairs->append(pair);
    }
  }
  return pairs;
}

} // namespace uikit
