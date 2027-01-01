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

#ifndef OSXCROSS_IBTOOL_UIKIT_CELL_ARCHIVES_H
#define OSXCROSS_IBTOOL_UIKIT_CELL_ARCHIVES_H

// The NIBs of the prototypes of the table and collection views of the view of
// a controller: which there are, what each has and what the view gets of them.

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "document/document.h"
#include "document/problems.h"
#include "nib/builder.h"
#include "uikit/connection-list.h"
#include "uikit/connections.h"
#include "uikit/members.h"
#include "uikit/storyboard.h"

namespace uikit {

// Whether 'node' is a prototype that can have a segue of its own.
bool isCell(const document::Node &node);

// The order of the prototypes of one collection view: its cells, its header,
// its footer.
int getPrototypeRank(const document::Node &node);

// Gives the NIB of a view those of its prototypes, which it no longer has.
void findCells(Archive &view, document::Problems &problems);

// Puts the connections of prototypes into their NIBs, and what they name
// outside of these into the outside objects of them and of the view.
class CellConnections {
public:
  // 'responders': the First Responders of the scenes. 'members' has the NIBs
  // of 'archives'.
  CellConnections(std::vector<Archive> &archives,
                  const std::set<const document::Node *> &responders,
                  const Members &members, document::Problems &problems);

  // False if neither end of the connection is in a prototype.
  bool assign(const Connection &connection);
  // After all connections: gives the NIBs of the views what only their
  // prototypes name.
  void finish();

private:
  struct Cell {
    Archive *view, *cell;
  };
  const Cell *find(const document::Node *node) const;
  void addOutside(Archive &archive, const document::Node *node);

  std::map<const document::Node *, Cell> cells; // by their element
  // Outside objects of views that only prototypes have named so far.
  std::vector<std::pair<Archive *, const document::Node *>> named;
  // Those that the outside objects of an archive have.
  std::map<const Archive *, std::set<const document::Node *>> listed;
  const std::set<const document::Node *> &responders;
  const Members &members;
  const std::vector<Archive> &archives;
  document::Problems &problems;
};

// What the fill function of a table or collection view finds with
// nib::Builder::getNamed() if the NIBs of its prototypes are made.
std::string getPrototypesName(const document::Node &view);

// Before the views are compiled.
void announceCellNibs(const Archive &view, nib::Builder &builder);

// Makes the NIBs of the prototypes and gives each table and collection view its
// own. 'surroundings' has the proxies of the NIB of the view. False if one
// cannot be made.
bool addCellNibs(const Archive &view, const Surroundings &surroundings,
                 nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CELL_ARCHIVES_H
