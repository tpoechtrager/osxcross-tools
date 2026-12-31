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

#include "harness/storages.h"

#include <algorithm>
#include <cstring>
#include <set>
#include <utility>

#include "common/base/util/text.h"

namespace harness {

using resources::NibArchive;

namespace {

const std::string &getClassName(const NibArchive &archive, size_t object) {
  return archive.classes[archive.objects[object].classIndex].name;
}

bool isSet(const std::string &name) {
  return name == "NSSet" || name == "NSMutableSet";
}

// Whether the values of the key are objects of the document, such as a view or
// a constraint, or sets of them.
bool isReference(const std::string &key) {
  return key == "UIObject" || key == "UITopLevelObject";
}

bool isReferenceSet(const std::string &key) {
  return key == "UIAddedObjects" || key == "UIRemovedObjects" ||
         key == "UIRelationshipCandidates";
}

// A number for each distinct content of the objects of an archive. Two storages
// are equal if they have the same one: an object of the document is equal only
// to itself, everything else that a storage is made of to what has the same
// content.
class Contents {
public:
  explicit Contents(const NibArchive &archive) : archive(archive) {}

  // False for a cycle and for objects that are more than MaxDepth deep, which
  // get no number. 'references': the values of the object are objects of the
  // document.
  bool number(size_t object, bool references, size_t &result,
              size_t depth = 0) {
    const auto key = std::make_pair(object, references);
    const auto found = numbers.find(key);
    if (found != numbers.end()) {
      result = found->second;
      return true;
    }
    if (depth > MaxDepth || !open.insert(key).second)
      return false;
    const std::string &name = getClassName(archive, object);
    std::vector<std::string> values;
    for (const NibArchive::Value &value : archive.objects[object].values) {
      const std::string &label = archive.keys[value.key];
      std::string text = label + " " + std::to_string(value.type) + " ";
      if (value.type != NibArchive::OBJECT) {
        uint64_t bits;
        std::memcpy(&bits, &value.number, sizeof(bits));
        text += std::to_string(value.integer) + " " + std::to_string(bits) +
                " " + util::toString(value.data);
      } else if (references || isReference(label)) {
        text += "@" + std::to_string(value.integer);
      } else {
        size_t child = 0;
        if (!number(value.integer, isReferenceSet(label), child, depth + 1))
          return false;
        text += "#" + std::to_string(child);
      }
      values.push_back(std::to_string(text.size()) + ":" + text);
    }
    open.erase(key);
    if (isSet(name))
      std::sort(values.begin(), values.end());
    std::string content = name + "(";
    for (const std::string &value : values)
      content += value;
    result = contents.emplace(content, contents.size()).first->second;
    numbers.emplace(key, result);
    return true;
  }

private:
  static const size_t MaxDepth = 64;

  const NibArchive &archive;
  std::map<std::pair<size_t, bool>, size_t> numbers;
  std::set<std::pair<size_t, bool>> open;
  std::map<std::string, size_t> contents;
};

// The object that the key refers to, or SIZE_MAX.
size_t follow(const NibArchive &archive, size_t object,
              const std::string &key) {
  for (const NibArchive::Value &value : archive.objects[object].values)
    if (archive.keys[value.key] == key && value.type == NibArchive::OBJECT)
      return value.integer;
  return SIZE_MAX;
}

// The property that a storage is for, as text.
std::string getProperty(const NibArchive &archive, size_t storage) {
  std::string path;
  const size_t text = follow(archive, storage, "UIKeyPath");
  if (text != SIZE_MAX)
    for (const NibArchive::Value &value : archive.objects[text].values)
      path += util::toString(value.data);
  return std::to_string(follow(archive, storage, "UIObject")) + " " + path;
}

// The storages of one array.
struct List {
  size_t array;
  // The first occurrence of each storage and how often it is there, in the
  // order of the first occurrences.
  std::vector<size_t> first;
  std::vector<size_t> count;
  // The position in 'first' of each item, SIZE_MAX for one that is kept
  // because its property has other storages too.
  std::vector<size_t> at;
};

// The storage arrays of all lists of the archive. False if the tolerance
// cannot apply to it: an array that more than one value refers to, or content
// without a number.
bool readLists(const NibArchive &archive, std::vector<List> &lists) {
  std::vector<size_t> references(archive.objects.size());
  for (const NibArchive::Object &object : archive.objects)
    for (const NibArchive::Value &value : object.values)
      if (value.type == NibArchive::OBJECT)
        ++references[value.integer];

  Contents contents(archive);
  std::vector<std::vector<size_t>> numbers;
  std::vector<std::vector<std::string>> properties;
  // What the storages of each property hold, in all lists.
  std::map<std::string, std::set<size_t>> records;
  for (size_t i = 0; i < archive.objects.size(); ++i) {
    if (getClassName(archive, i) != "_UITraitStorageList")
      continue;
    List list;
    list.array = follow(archive, i, "UITraitStorages");
    if (list.array == SIZE_MAX)
      continue;
    if (references[list.array] != 1)
      return false;
    numbers.emplace_back();
    properties.emplace_back();
    for (const NibArchive::Value &value : archive.objects[list.array].values) {
      if (value.type != NibArchive::OBJECT)
        continue;
      size_t number = 0;
      if (!contents.number(value.integer, /*references=*/false, number))
        return false;
      numbers.back().push_back(number);
      properties.back().push_back(getProperty(archive, value.integer));
      records[properties.back().back()].insert(number);
    }
    lists.push_back(list);
  }

  for (size_t i = 0; i < lists.size(); ++i) {
    List &list = lists[i];
    std::map<size_t, size_t> seen;
    for (size_t item = 0; item < numbers[i].size(); ++item) {
      const auto found = seen.emplace(numbers[i][item], list.first.size());
      if (found.second) {
        list.first.push_back(item);
        list.count.push_back(0);
      }
      ++list.count[found.first->second];
      list.at.push_back(records[properties[i][item]].size() > 1
                            ? SIZE_MAX
                            : found.first->second);
    }
  }
  return true;
}

// Keeps of each storage only the first one.
void removeRepeated(NibArchive &archive, const List &list) {
  std::vector<NibArchive::Value> values;
  size_t item = 0;
  for (const NibArchive::Value &value : archive.objects[list.array].values) {
    if (value.type == NibArchive::OBJECT) {
      const size_t at = list.at[item];
      if (at != SIZE_MAX && list.first[at] != item++)
        continue;
      if (at == SIZE_MAX)
        ++item;
    }
    values.push_back(value);
  }
  archive.objects[list.array].values = values;
}

std::vector<bool> findReachable(const NibArchive &archive) {
  std::vector<bool> reachable(archive.objects.size());
  std::vector<size_t> open = {0};
  reachable[0] = true;
  while (!open.empty()) {
    const size_t object = open.back();
    open.pop_back();
    for (const NibArchive::Value &value : archive.objects[object].values)
      if (value.type == NibArchive::OBJECT && !reachable[value.integer]) {
        reachable[value.integer] = true;
        open.push_back(value.integer);
      }
  }
  return reachable;
}

// Whether the objects that were not reachable 'before' refer to none that no
// longer is in 'archive'. removeUnused() keeps them.
bool canRemove(const NibArchive &archive, const std::vector<bool> &before) {
  const std::vector<bool> after = findReachable(archive);
  for (size_t i = 0; i < archive.objects.size(); ++i) {
    if (before[i])
      continue;
    for (const NibArchive::Value &value : archive.objects[i].values)
      if (value.type == NibArchive::OBJECT && before[value.integer] &&
          !after[value.integer])
        return false;
  }
  return true;
}

// Removes the objects that were reachable 'before' and no longer are.
void removeUnused(Tree &tree, const std::vector<bool> &before) {
  NibArchive &archive = tree.archive;
  const std::vector<bool> after = findReachable(archive);
  std::vector<size_t> at(archive.objects.size());
  std::vector<NibArchive::Object> objects;
  for (size_t i = 0; i < archive.objects.size(); ++i) {
    at[i] = objects.size();
    if (after[i] || !before[i])
      objects.push_back(archive.objects[i]);
  }
  for (NibArchive::Object &object : objects)
    for (NibArchive::Value &value : object.values)
      if (value.type == NibArchive::OBJECT)
        value.integer = static_cast<int64_t>(at[value.integer]);
  archive.objects.swap(objects);

  std::map<size_t, std::shared_ptr<Tree>> embedded;
  for (const auto &entry : tree.embedded)
    if (after[entry.first] || !before[entry.first])
      embedded[at[entry.first]] = entry.second;
  tree.embedded.swap(embedded);
}

} // unnamed namespace

size_t removeStorageCopies(Tree &reference, Tree &ours) {
  size_t surplus = 0;
  // Embedded archives belong together in the order of their objects.
  for (auto one = reference.embedded.begin(), other = ours.embedded.begin();
       one != reference.embedded.end() && other != ours.embedded.end();
       ++one, ++other)
    surplus += removeStorageCopies(*one->second, *other->second);

  std::vector<List> a, b;
  if (!readLists(reference.archive, a) || !readLists(ours.archive, b) ||
      a.size() != b.size())
    return surplus;
  const std::vector<bool> usedA = findReachable(reference.archive),
                          usedB = findReachable(ours.archive);
  NibArchive changedA = reference.archive, changedB = ours.archive;
  size_t removed = 0;
  for (size_t i = 0; i < a.size(); ++i) {
    bool fewer = false, fits = a[i].first.size() == b[i].first.size();
    size_t more = 0;
    for (size_t s = 0; fits && s < a[i].count.size(); ++s) {
      fits = b[i].count[s] <= a[i].count[s];
      fewer = fewer || b[i].count[s] < a[i].count[s];
      more += a[i].count[s] - b[i].count[s];
    }
    if (!fits || !fewer)
      continue;
    removeRepeated(changedA, a[i]);
    removeRepeated(changedB, b[i]);
    removed += more;
  }
  if (!removed || !canRemove(changedA, usedA) || !canRemove(changedB, usedB))
    return surplus;
  reference.archive = std::move(changedA);
  ours.archive = std::move(changedB);
  removeUnused(reference, usedA);
  removeUnused(ours, usedB);
  return surplus + removed;
}

} // namespace harness
