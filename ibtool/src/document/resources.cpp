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

#include "document/resources.h"

#include "document/reader.h"

namespace document {

const Node *findResource(const Document &document, const char *element,
                         const std::string &name, Problems &problems) {
  Reader root(document.getRoot(), problems);
  const Node *resources = root.child("resources", "");
  if (!resources)
    return nullptr;
  Reader list(*resources, problems);
  const Node *found = nullptr;
  for (const Node *child : resources->getChildren()) {
    if (child->getName() != element)
      continue;
    for (const auto &attribute : child->getAttributes()) {
      if (attribute.first != "name" || attribute.second != name)
        continue;
      if (found)
        problems.add(*child, "There are two resources \"" + name + "\".");
      found = child;
      Reader resource(*child, problems);
      resource.text("name", "");
    }
  }
  return found;
}

} // namespace document
