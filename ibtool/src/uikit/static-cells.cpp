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

#include "uikit/static-cells.h"

#include <cmath>
#include <limits>

#include "nib/localized-text.h"
#include "uikit/walk.h"

namespace uikit {

const char *const StaticDataSourceName = "static data source";

namespace {

// The key of all sections without cells.
const char *const NoRowsName = "no static rows";

// The <string> child or the attribute 'key' of a section.
void setTitle(document::Reader &reader, const char *key,
              const char *property, resources::Object &section,
              nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  if (!reader.has(key) && !document::findChild(node, "string", key))
    return;
  const std::string title = reader.string(key, "");
  section.setObject(property,
                    nib::makeLocalizedText(builder, node, key, title));
}

resources::Object *makeRow(const document::Node &cell,
                           resources::Object &object, nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *row =
      graph.make("UITableViewRow", "UITableViewRow");
  row->setObject("UITableRowCell", &object);
  // The height of the frame of the cell is not that of the row.
  document::Reader reader(cell, builder.getPass().problems);
  const double height = reader.number("rowHeight", -1);
  if (std::fabs(height) > std::numeric_limits<float>::max())
    reader.refuse("rowHeight");
  else
    row->setNumber("UITableRowHeight", static_cast<float>(height));
  return row;
}

} // unnamed namespace

bool hasStaticCells(const document::Node &view) {
  const std::string *mode = document::findValue(view, "dataMode");
  return view.getName() == "tableView" && mode && *mode == "static";
}

std::vector<std::vector<const document::Node *>>
getStaticCells(const document::Node &view) {
  std::vector<std::vector<const document::Node *>> sections;
  const document::Node *list = document::findChild(view, "sections", "");
  if (!list)
    return sections;
  for (const document::Node *section : list->getChildren()) {
    sections.emplace_back();
    if (const document::Node *cells =
            document::findChild(*section, "cells", ""))
      for (const document::Node *cell : cells->getChildren())
        if (cell->getName() == "tableViewCell")
          sections.back().push_back(cell);
  }
  return sections;
}

void compileStaticSections(document::Reader &reader, nib::Builder &builder) {
  const document::Node &view = reader.getNode();
  const document::Node *controller = view.getParent();
  // Apple's ibtool refuses them anywhere else.
  if (view.getKey() != "view" || !controller ||
      controller->getName() != "tableViewController") {
    reader.refuse("dataMode");
    return;
  }
  // What Apple's ibtool does with both was not measured.
  if (document::findChild(view, "prototypes", "")) {
    reader.refuseElement("with static cells and prototypes is not supported");
    return;
  }
  const document::Node *sections = reader.child("sections", "");
  if (!sections || sections->getChildren().empty()) {
    reader.refuseElement("with static cells and without sections is not "
                         "supported");
    return;
  }
  reader.expect("dataMode", "static");
  builder.getNamed(StaticDataSourceName) = builder.compile(*sections);
}

void fillStaticSections(document::Reader &reader, resources::Object &object,
                        nib::Builder &builder) {
  resources::Object *list = builder.getGraph().list("NSArray");
  Note &note = getNote(reader.getNode(), builder);
  for (const document::Node *child : reader.getNode().getChildren())
    if (child->getName() == "tableViewSection")
      if (resources::Object *section = builder.compile(*child)) {
        list->append(section);
        note.references.push_back(section);
      }
  object.setObject("UITableSections", list);
}

void fillStaticSection(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  if (!reader.requireID())
    return;
  setTitle(reader, "headerTitle", "UITableSectionHeaderTitle", object,
           builder);
  setTitle(reader, "footerTitle", "UITableSectionFooterTitle", object,
           builder);
  std::vector<resources::Object *> rows;
  Note &note = getNote(reader.getNode(), builder);
  if (const document::Node *cells = reader.child("cells", "")) {
    document::Reader list(*cells, builder.getPass().problems);
    for (const document::Node *cell : cells->getChildren())
      if (cell->getName() == "tableViewCell")
        if (resources::Object *compiled = builder.compile(*cell)) {
          rows.push_back(makeRow(*cell, *compiled, builder));
          note.references.push_back(compiled);
        }
  }
  resources::Object *&empty = builder.getNamed(NoRowsName);
  resources::Object *list = rows.empty() ? empty : nullptr;
  if (!list) {
    list = graph.list("NSArray");
    for (resources::Object *row : rows)
      list->append(row);
    if (rows.empty())
      empty = list;
  }
  object.setObject("UITableSectionRows", list);
}

void checkStaticCollections(const Archive &archive,
                            document::Problems &problems) {
  for (const Connection &connection : archive.connections)
    if (connection.kind == Connection::COLLECTION) {
      problems.add(*connection.node,
                   document::describe(*connection.node) +
                       " in a view with static cells is not supported.");
      break;
    }
}

} // namespace uikit
