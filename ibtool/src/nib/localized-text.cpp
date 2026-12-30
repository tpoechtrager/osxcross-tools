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

#include "nib/localized-text.h"

namespace nib {

resources::Object *makeLocalizedText(Builder &builder,
                                     const document::Node &node,
                                     const std::string &attribute,
                                     const std::string &text) {
  resources::Graph &graph = builder.getGraph();
  if (!builder.getPass().target.localized || text.empty())
    return graph.text("NSString", text);

  if (node.getID().empty())
    builder.getPass().problems.add(node, document::describe(node) +
                                             " with a text needs an id.");
  resources::Object *result = graph.text("NSLocalizableString", text);
  result->setObject("NSKey", graph.text("NSString",
                                        node.getID() + "." + attribute));
  result->setObject("NSDev", graph.text("NSString", text));
  return result;
}

} // namespace nib
