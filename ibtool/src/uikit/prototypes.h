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

#ifndef OSXCROSS_IBTOOL_UIKIT_PROTOTYPES_H
#define OSXCROSS_IBTOOL_UIKIT_PROTOTYPES_H

// The prototype cells and reusable views of the table and collection views of
// a storyboard. The view keeps the NIB of each in a dictionary by its reuse
// identifier.

#include <string>
#include <utility>
#include <vector>

#include "common/formats/resources/object-graph.h"
#include "common/base/util/bytes.h"
#include "document/document.h"
#include "document/problems.h"

namespace uikit {

struct Prototype {
  const document::Node *node;
  std::string key;    // in the dictionary
  bool supplementary; // a header or footer of a collection view
};

// The prototypes of a <tableView> or <collectionView> that get a NIB, in the
// order of the dictionaries: by key. One without a reuse identifier gets none.
// Refuses two with one key and a key that is not ASCII.
std::vector<Prototype> readPrototypes(const document::Node &view,
                                      document::Problems &problems);

struct PrototypeNib {
  Prototype prototype;
  util::Bytes data; // the NIB
  // The names of the proxies of that NIB and the objects of the NIB of the
  // view that they stand for, in the order of the dictionary.
  std::vector<std::pair<std::string, resources::Object *>> external;
};

// Writes the dictionaries of the prototypes into the table or collection view.
// 'nibs' is in the order of readPrototypes(). Without any, writes nothing.
void setPrototypeNibs(resources::Object &view, bool table,
                      const std::vector<PrototypeNib> &nibs,
                      resources::Graph &graph);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_PROTOTYPES_H
