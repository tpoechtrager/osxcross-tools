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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/formats/image/apfs/node-cache.h"

namespace image {
namespace apfs {

size_t NodeCache::cost(const Node &node) {
  // The entries of the list and the map are estimated.
  return node.size() + node.hash.size() + sizeof(Node) + 128;
}

NodeRef NodeCache::find(uint32_t tree, uint64_t id) {
  const auto found = index.find(Name{tree, id});

  if (found == index.end())
    return NodeRef();

  order.splice(order.begin(), order, found->second);
  return found->second->node;
}

void NodeCache::insert(uint32_t tree, uint64_t id, const NodeRef &node) {
  const Name name = {tree, id};
  const auto found = index.find(name);

  if (found != index.end()) {
    used -= cost(*found->second->node);
    order.erase(found->second);
    index.erase(found);
  }

  order.push_front(Entry{name, node});
  index[name] = order.begin();
  used += cost(*node);

  while (used > limit && order.size() > 1) {
    used -= cost(*order.back().node);
    index.erase(order.back().name);
    order.pop_back();
  }
}

} // namespace apfs
} // namespace image
