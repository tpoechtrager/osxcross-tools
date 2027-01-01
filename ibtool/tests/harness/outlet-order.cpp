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

#include "harness/outlet-order.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "common/base/util/text.h"

namespace harness {

using resources::NibArchive;

namespace {

const NibArchive::Value *findValue(const NibArchive &archive, size_t object,
                                   const char *key) {
  for (const NibArchive::Value &value : archive.objects[object].values)
    if (archive.keys[value.key] == key)
      return &value;
  return nullptr;
}

// The object that the value of 'key' refers to, or -1.
int64_t follow(const NibArchive &archive, size_t object, const char *key) {
  const NibArchive::Value *value = findValue(archive, object, key);
  return value && value->type == NibArchive::OBJECT ? value->integer : -1;
}

std::string getLabel(const NibArchive &archive, size_t connection) {
  const int64_t text = follow(archive, connection, "UILabel");
  const NibArchive::Value *bytes =
      text < 0 ? nullptr : findValue(archive, text, "NS.bytes");
  return bytes ? util::toString(bytes->data) : std::string();
}

// The ends of an outlet.
typedef std::pair<int64_t, int64_t> Pair;

// The "storyboard" outlets at the start of the connections.
struct Block {
  std::vector<size_t> objects;
  std::vector<Pair> pairs;
};

// False for another NIB than that of a controller, or if the block is not the
// only place of such connections.
bool readBlock(const NibArchive &archive, Block &block) {
  if (archive.objects.empty())
    return false;
  const int64_t list = follow(archive, 0, "UINibConnectionsKey");
  if (list < 0)
    return false;
  bool controller = false, inside = true;
  for (const NibArchive::Value &value : archive.objects[list].values) {
    if (value.type != NibArchive::OBJECT)
      continue;
    const size_t connection = value.integer;
    const std::string label = getLabel(archive, connection);
    // Only the NIB of a controller has this outlet.
    controller |= label == "sceneViewController";
    const bool ours =
        label == "storyboard" &&
        archive.classes[archive.objects[connection].classIndex].name ==
            "UIRuntimeOutletConnection";
    if (label == "storyboard" && (!ours || !inside))
      return false;
    inside &= ours;
    if (!inside)
      continue;
    block.objects.push_back(connection);
    block.pairs.emplace_back(follow(archive, connection, "UISource"),
                             follow(archive, connection, "UIDestination"));
  }
  return controller && !block.objects.empty();
}

// Moves the connections of the block into the order of their pairs.
void sortBlock(NibArchive &archive, const Block &block) {
  std::vector<std::pair<Pair, NibArchive::Object>> sorted;
  for (size_t i = 0; i < block.objects.size(); ++i)
    sorted.emplace_back(block.pairs[i], archive.objects[block.objects[i]]);
  std::sort(sorted.begin(), sorted.end(),
            [](const std::pair<Pair, NibArchive::Object> &a,
               const std::pair<Pair, NibArchive::Object> &b) {
              return a.first < b.first;
            });
  for (size_t i = 0; i < block.objects.size(); ++i)
    archive.objects[block.objects[i]] = sorted[i].second;
}

} // unnamed namespace

bool tolerateOutletOrder(Tree &reference, Tree &ours) {
  Block a, b;
  if (!readBlock(reference.archive, a) || !readBlock(ours.archive, b) ||
      a.pairs == b.pairs)
    return false;
  std::vector<Pair> pairs = a.pairs, others = b.pairs;
  std::sort(pairs.begin(), pairs.end());
  std::sort(others.begin(), others.end());
  if (pairs != others ||
      std::adjacent_find(pairs.begin(), pairs.end()) != pairs.end())
    return false;
  sortBlock(reference.archive, a);
  sortBlock(ours.archive, b);
  return true;
}

} // namespace harness
