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

#include "uikit/connection-list.h"

#include <set>
#include <tuple>

#include "document/reader.h"
#include "uikit/cell-archives.h"

namespace uikit {

const char *getTemplateOutlet(const document::Node &segue) {
  const std::string *trigger = document::findValue(segue, "trigger");
  return trigger && *trigger == "accessoryAction"
             ? "accessoryActionSegueTemplate"
             : "selectionSegueTemplate";
}

void readConnectionList(const document::Node &source,
                        const document::Node &list,
                        const document::Document &document,
                        document::Problems &problems,
                        std::vector<Connection> &connections) {
  std::set<std::string> outlets, collections;
  std::set<std::tuple<std::string, std::string, std::string>> actions;
  bool hasPlainAction = false;
  const auto refuse = [&](const document::Node &node,
                          const std::string &reason) {
    problems.add(node, document::describe(node) + " " + reason + ".");
  };
  // A cell gets an outlet for the template of each of its segues.
  if (isCell(source))
    for (const document::Node *child : list.getChildren())
      if (child->getName() == "segue")
        outlets.insert(getTemplateOutlet(*child));
  for (const document::Node *child : list.getChildren()) {
    const bool action = child->getName() == "action";
    const bool collection = child->getName() == "outletCollection";
    if (!action && !collection && child->getName() != "outlet")
      continue;
    const auto get = [child](const char *name) {
      const std::string *value = document::findValue(*child, name);
      return value ? *value : std::string();
    };
    const std::string label = get(action ? "selector" : "property");
    const std::string destination = get("destination");
    connections.push_back(Connection{
        action ? Connection::ACTION
               : collection ? Connection::COLLECTION : Connection::OUTLET,
        child, &source, document.find(destination)});
    if (label.empty())
      continue;
    if (collection) {
      collections.insert(label);
    } else if (!action) {
      if (!outlets.insert(label).second)
        refuse(*child, "is a second outlet \"" + label +
                           "\" of one object, which is not supported");
    } else {
      const std::string events = get("eventType");
      // Apple's ibtool keeps only the last one without events.
      if (events.empty()) {
        if (hasPlainAction)
          refuse(*child, "is a second action of one object without an event "
                         "type, which is not supported");
        hasPlainAction = true;
      }
      if (!actions.insert(std::make_tuple(label, events, destination)).second)
        refuse(*child, "repeats an action, which is not supported");
    }
  }
  for (const std::string &label : collections)
    if (outlets.count(label))
      refuse(list, "has an outlet and an outlet collection \"" + label +
                       "\", which is not supported");
}

} // namespace uikit
