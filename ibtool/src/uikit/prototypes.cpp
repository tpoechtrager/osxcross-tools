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

#include "uikit/prototypes.h"

#include <algorithm>
#include <set>

#include "document/reader.h"

namespace uikit {

namespace {

bool isAscii(const std::string &text) {
  for (const char c : text)
    if (static_cast<unsigned char>(c) >= 0x80)
      return false;
  return true;
}

// The key of 'node' without the reuse identifier; null for another element
// than a prototype of 'view'.
const char *getPrefix(const document::Node &view, const document::Node &list,
                      const document::Node &node) {
  if (view.getName() == "tableView")
    return list.getName() == "prototypes" && node.getName() == "tableViewCell"
               ? ""
               : nullptr;
  if (&list != &view)
    return list.getName() == "cells" && node.getName() == "collectionViewCell"
               ? ""
               : nullptr;
  if (node.getName() != "collectionReusableView")
    return nullptr;
  if (node.getKey() == "sectionHeaderView")
    return "UICollectionElementKindSectionHeader/";
  if (node.getKey() == "sectionFooterView")
    return "UICollectionElementKindSectionFooter/";
  return nullptr;
}

void readList(const document::Node &view, const document::Node &list,
              document::Problems &problems,
              std::vector<Prototype> &prototypes) {
  for (const document::Node *node : list.getChildren()) {
    const char *prefix = getPrefix(view, list, *node);
    const std::string *identifier =
        prefix ? document::findValue(*node, "reuseIdentifier") : nullptr;
    // Apple's ibtool leaves out one without, with a warning.
    if (!identifier || identifier->empty())
      continue;
    // Apple's ibtool does not order other identifiers by their bytes.
    if (!isAscii(*identifier))
      document::Reader(*node, problems)
          .refuseElement("with a reuse identifier that is not ASCII is not "
                         "supported");
    prototypes.push_back({node, prefix + *identifier, *prefix != 0});
  }
}

} // unnamed namespace

std::vector<Prototype> readPrototypes(const document::Node &view,
                                      document::Problems &problems) {
  std::vector<Prototype> prototypes;
  for (const document::Node *list : view.getChildren())
    if (list->getName() == "prototypes" || list->getName() == "cells")
      readList(view, *list, problems, prototypes);
  // The supplementary views are children of the collection view itself.
  if (view.getName() == "collectionView")
    readList(view, view, problems, prototypes);
  std::stable_sort(prototypes.begin(), prototypes.end(),
                   [](const Prototype &a, const Prototype &b) {
                     return a.key < b.key;
                   });
  std::set<std::pair<bool, std::string>> keys;
  for (const Prototype &prototype : prototypes)
    if (!keys.insert({prototype.supplementary, prototype.key}).second)
      document::Reader(*prototype.node, problems)
          .refuseElement("with the reuse identifier of another prototype is "
                         "not supported");
  return prototypes;
}

void setPrototypeNibs(resources::Object &view, bool table,
                      const std::vector<PrototypeNib> &nibs,
                      resources::Graph &graph) {
  const auto set = [&](const char *key, bool supplementary, bool external) {
    resources::Object *dictionary = nullptr;
    for (const PrototypeNib &nib : nibs) {
      if (nib.prototype.supplementary != supplementary)
        continue;
      if (!dictionary)
        dictionary = graph.dictionary("NSMutableDictionary");
      resources::Object *value;
      if (external) {
        value = graph.dictionary("NSMutableDictionary");
        for (const auto &proxy : nib.external)
          value->append(graph.text("NSString", proxy.first), proxy.second);
      } else {
        value = graph.make("UINib", "UINib");
        value->setBoolean("captureEnclosingNIBBundleOnDecode", true);
        value->setObject("archiveData", graph.data("NSData", nib.data));
      }
      dictionary->append(graph.text("NSString", nib.prototype.key), value);
    }
    // A kind without prototypes has neither of its two.
    if (dictionary)
      view.setObject(key, dictionary);
  };
  if (table) {
    set("UITableViewCellPrototypeNibs", false, false);
    set("UITableViewCellPrototypeNibExternalObjects", false, true);
  } else {
    set("UICollectionViewCellPrototypeNibExternalObjects", false, true);
    set("UICollectionViewSupplementaryViewPrototypeNibExternalObjects", true,
        true);
    set("UICollectionViewCellNibDict", false, false);
    set("UICollectionViewSupplementaryViewNibDict", true, false);
  }
}

} // namespace uikit
