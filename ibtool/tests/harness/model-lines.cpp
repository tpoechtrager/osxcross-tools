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

#include "harness/model-lines.h"

#include <algorithm>

#include "document/reader.h"

namespace harness {

namespace {

void addValues(const std::string &name, const plist::Value &value,
               std::vector<std::string> &lines) {
  if (!value.isDict()) {
    lines.push_back("info " + name + " " +
                    (value.type == plist::Value::INTEGER ? "#" : "") +
                    value.string);
    return;
  }
  // A dictionary is a line of its own too: Apple's tool writes empty ones.
  lines.push_back("info " + name + " {}");
  for (size_t i = 0; i < value.size(); ++i)
    addValues(name + "/" + value.keys[i], value.values[i], lines);
}

// Without a default case the compiler warns about a kind that has no name.
const char *getKind(uikit::Connection::Kind kind) {
  switch (kind) {
  case uikit::Connection::OUTLET:
    return "outlet";
  case uikit::Connection::COLLECTION:
    return "collection";
  case uikit::Connection::ACTION:
    return "action";
  case uikit::Connection::SEGUE:
    return "segue";
  case uikit::Connection::EMBED:
    return "embed";
  case uikit::Connection::TEMPLATE:
    return "template";
  }
  return "";
}

const char *getKind(uikit::TopObject::Kind kind) {
  switch (kind) {
  case uikit::TopObject::CHILD_PLACEHOLDER:
    return "child-placeholder";
  case uikit::TopObject::FILES_OWNER:
    return "files-owner";
  case uikit::TopObject::FIRST_RESPONDER:
    return "first-responder";
  case uikit::TopObject::STORYBOARD:
    return "storyboard";
  case uikit::TopObject::OBJECT:
    return "object";
  }
  return "";
}

} // unnamed namespace

std::vector<std::string> describeModel(const uikit::Storyboard &storyboard) {
  std::vector<std::string> lines;
  for (const uikit::Archive &archive : storyboard.archives)
    lines.push_back("nib " + archive.name);
  const plist::Value info = storyboard.makeInfo();
  for (size_t i = 0; i < info.size(); ++i)
    addValues(info.keys[i], info.values[i], lines);
  std::sort(lines.begin(), lines.end());
  return lines;
}

std::vector<std::string> describeObjects(const uikit::Storyboard &storyboard) {
  std::vector<std::string> lines;
  for (const uikit::Archive &archive : storyboard.archives) {
    const std::string &nib = archive.name;
    lines.push_back("principal " + nib + " " + archive.principal->getID());
    for (const document::Node *node : archive.part.roots)
      lines.push_back("root " + nib + " " + node->getID());
    for (const document::Node *node : archive.part.excluded)
      lines.push_back("excluded " + nib + " " + node->getID());
    for (const uikit::TopObject &object : archive.topLevel)
      lines.push_back("top " + nib + " " + getKind(object.kind) +
                      (object.node ? " " + object.node->getID()
                                   : std::string()));
    std::vector<std::string> outside;
    for (const document::Node *node : archive.outside)
      outside.push_back("outside " + nib + " " + node->getID());
    std::sort(outside.begin(), outside.end());
    lines.insert(lines.end(), outside.begin(), outside.end());
    for (const uikit::Connection &connection : archive.connections) {
      const std::string *name = document::findValue(
          *connection.node, connection.kind == uikit::Connection::ACTION
                                ? "selector"
                                : "property");
      lines.push_back("connection " + nib + " " + getKind(connection.kind) +
                      " " + (name ? *name : "-") + " " +
                      connection.source->getID() + " " +
                      connection.destination->getID());
    }
  }
  return lines;
}

} // namespace harness
