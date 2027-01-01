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

#include "harness/nib-model.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <set>

#include "common/formats/resources/nib-encoder.h"
#include "nib/class-rules.h"

namespace harness {

using resources::NibArchive;
using resources::Object;

namespace {

// Only the archives of UIKit have a trailer.
bool isUIKit(const NibArchive &archive) { return !archive.trailer.empty(); }

const resources::ClassRules &getRules(const NibArchive &archive) {
  // Without rules, nothing can be rebuilt, which the tests would see.
  static resources::ClassRules appKit, uiKit;
  std::string error;
  if (!appKit.find("NSObject"))
    appKit.parse(nib::AppKitClassRules, nib::AppKitClassRuleCount, error);
  if (!uiKit.find("NSObject"))
    uiKit.parse(nib::UIKitClassRules, nib::UIKitClassRuleCount, error);
  return isUIKit(archive) ? uiKit : appKit;
}

// The class whose rules an object follows.
std::string getRuleClass(const NibArchive &archive, size_t object);

const std::string &getClass(const NibArchive &archive, size_t object) {
  return archive.classes[archive.objects[object].classIndex].name;
}

const NibArchive::Value *findValue(const NibArchive &archive, size_t object,
                                   const std::string &key) {
  for (const NibArchive::Value &value : archive.objects[object].values)
    if (archive.keys[value.key] == key)
      return &value;
  return nullptr;
}

// The object that the key refers to, or SIZE_MAX.
size_t follow(const NibArchive &archive, size_t object,
              const std::string &key) {
  const NibArchive::Value *value = findValue(archive, object, key);
  return value && value->type == NibArchive::OBJECT
             ? static_cast<size_t>(value->integer)
             : SIZE_MAX;
}

std::string getText(const NibArchive &archive, size_t object) {
  if (object == SIZE_MAX)
    return std::string();
  const NibArchive::Value *value = findValue(archive, object, "NS.bytes");
  return value ? util::toString(value->data) : std::string();
}

std::vector<size_t> getItems(const NibArchive &archive, size_t list) {
  std::vector<size_t> items;
  if (list == SIZE_MAX)
    return items;
  for (const NibArchive::Value &value : archive.objects[list].values)
    if (value.type == NibArchive::OBJECT)
      items.push_back(value.integer);
  return items;
}

// Puts the items into the list in the order of 'items'.
void setItems(NibArchive &archive, size_t list,
              const std::vector<size_t> &items) {
  size_t next = 0;
  for (NibArchive::Value &value : archive.objects[list].values)
    if (value.type == NibArchive::OBJECT)
      value.integer = items[next++];
}

// The key of a class swapper with the name of the class that it stands for,
// or null.
const char *getSwapperKey(const std::string &name) {
  if (name == "NSClassSwapper")
    return "NSOriginalClassName";
  return name == "UIClassSwapper" ? "UIOriginalClassName" : nullptr;
}

std::string getRuleClass(const NibArchive &archive, size_t object) {
  const std::string &name = getClass(archive, object);
  const char *const key = getSwapperKey(name);
  return key ? getText(archive, follow(archive, object, key)) : name;
}

// Whether a class swapper refers to a string with the name of a class.
bool hasOriginalClass(const NibArchive &archive, size_t object,
                      const char *key) {
  const size_t text = follow(archive, object, key);
  if (text == SIZE_MAX || (getClass(archive, text) != "NSString" &&
                           getClass(archive, text) != "NSMutableString"))
    return false;
  const NibArchive::Value *bytes = findValue(archive, text, "NS.bytes");
  return bytes && bytes->type == NibArchive::DATA && !bytes->data.empty();
}

bool isConditional(const NibArchive &archive, size_t object,
                   const std::string &key) {
  if (const resources::ClassRule *rule =
          getRules(archive).find(getRuleClass(archive, object)))
    for (const resources::KeyRule &entry : rule->keys)
      if (entry.name == key)
        return entry.conditional;
  return false;
}

bool isList(const std::string &name) {
  return name == "NSArray" || name == "NSMutableArray" || name == "NSSet" ||
         name == "NSMutableSet" || name == "NSOrderedSet";
}

bool isDictionary(const std::string &name) {
  return name == "NSDictionary" || name == "NSMutableDictionary";
}

// Without recursion: first an object for each one that the root reaches, then
// their values.
class Rebuilder {
public:
  Rebuilder(const Tree &tree, const std::string &runtime)
      : tree(tree), archive(tree.archive), runtime(runtime),
        graph(getRules(tree.archive)), made(archive.objects.size(), nullptr),
        skipped(archive.objects.size()) {}

  bool run(util::Bytes &data, std::string &error) {
    std::vector<size_t> reached(1, 0);
    make(0);
    for (size_t i = 0; i < reached.size(); ++i)
      for (const NibArchive::Value &value :
           archive.objects[reached[i]].values)
        if (value.type == NibArchive::OBJECT && !made[value.integer]) {
          make(value.integer);
          reached.push_back(value.integer);
        }
    for (const size_t index : reached)
      if (!fill(index, error))
        return false;
    return resources::encodeNib(graph, *made[0],
                                isUIKit(archive) ? resources::NIB_UIKIT
                                                 : resources::NIB_APPKIT,
                                data, error);
  }

private:
  void make(size_t index) {
    const std::string &name = getClass(archive, index);
    const std::vector<NibArchive::Value> &values =
        archive.objects[index].values;
    const NibArchive::Value *first = values.empty() ? nullptr : &values[0];
    Object *object = nullptr;
    if (isDictionary(name)) {
      object = graph.dictionary(name);
    } else if (isList(name)) {
      object = graph.list(name);
    } else if (name == "NSString" || name == "NSMutableString" ||
               name == "NSLocalizableString") {
      object = graph.text(name, getText(archive, index));
      skipped[index] = "NS.bytes";
    } else if (name == "NSNumber" && first) {
      const std::string &key = archive.keys[first->key];
      object = key == "NS.intval"    ? graph.integer(first->integer)
               : key == "NS.boolval" ? graph.boolean(first->type ==
                                                     NibArchive::BOOL_TRUE)
                                     : graph.real(first->number);
      skipped[index] = key;
    } else {
      std::string rule = getRuleClass(archive, index);
      if (!runtime.empty() &&
          (rule == "NSTableView" || rule == "NSOutlineView"))
        rule += "@10";
      object = graph.make(name, rule);
    }
    made[index] = object;
  }

  bool fill(size_t index, std::string &error) {
    const std::string &name = getClass(archive, index);
    Object *object = made[index];
    if (isList(name) || isDictionary(name)) {
      const bool dictionary = isDictionary(name);
      const std::vector<size_t> items = getItems(archive, index);
      for (size_t i = 0; i < items.size(); i += dictionary ? 2 : 1) {
        if (!dictionary)
          object->append(made[items[i]]);
        else if (i + 1 < items.size())
          object->append(made[items[i]], made[items[i + 1]]);
      }
      return true;
    }

    for (const NibArchive::Value &value : archive.objects[index].values) {
      const std::string &key = archive.keys[value.key];
      if (key == skipped[index])
        continue;
      switch (value.type) {
      case NibArchive::INT8:
      case NibArchive::INT16:
      case NibArchive::INT32:
      case NibArchive::INT64:
        object->setInteger(key, value.integer);
        break;
      case NibArchive::BOOL_FALSE:
      case NibArchive::BOOL_TRUE:
        object->setBoolean(key, value.type == NibArchive::BOOL_TRUE);
        break;
      case NibArchive::FLOAT:
      case NibArchive::DOUBLE:
        object->setNumber(key, value.number);
        break;
      case NibArchive::DATA: {
        const auto inner = tree.embedded.find(index);
        if (inner != tree.embedded.end() && key == "NS.bytes") {
          util::Bytes rebuilt;
          if (!Rebuilder(*inner->second, runtime).run(rebuilt, error))
            return false;
          object->setData(key, rebuilt);
        } else {
          object->setData(key, value.data);
        }
        break;
      }
      case NibArchive::NIL:
        object->setObject(key, nullptr);
        break;
      case NibArchive::OBJECT:
        object->setObject(key, made[value.integer]);
        break;
      }
    }
    return true;
  }

  const Tree &tree;
  const NibArchive &archive;
  std::string runtime;
  resources::Graph graph;
  std::vector<Object *> made;
  std::vector<std::string> skipped; // the key that made an object
};

// The tree with the class and key tables of each archive sorted by name.
void sortTables(Tree &tree) {
  for (auto &entry : tree.embedded)
    sortTables(*entry.second);

  const NibArchive archive = tree.archive;
  std::vector<std::string> classes, keys = archive.keys;
  for (const NibArchive::Class &entry : archive.classes)
    classes.push_back(entry.name);
  std::sort(classes.begin(), classes.end());
  std::sort(keys.begin(), keys.end());
  const auto at = [](const std::vector<std::string> &names,
                     const std::string &name) {
    return static_cast<uint32_t>(
        std::lower_bound(names.begin(), names.end(), name) - names.begin());
  };

  NibArchive &sorted = tree.archive;
  sorted.keys = keys;
  for (NibArchive::Class entry : archive.classes) {
    for (uint32_t &fallback : entry.fallbacks)
      fallback = at(classes, archive.classes[fallback].name);
    sorted.classes[at(classes, entry.name)] = entry;
  }
  for (NibArchive::Object &object : sorted.objects) {
    object.classIndex =
        at(classes, archive.classes[object.classIndex].name);
    for (NibArchive::Value &value : object.values)
      value.key = at(keys, archive.keys[value.key]);
  }
}

uint64_t hash(const std::string &text) {
  uint64_t value = 0xcbf29ce484222325u; // FNV-1a
  for (const char c : text)
    value = (value ^ static_cast<unsigned char>(c)) * 0x100000001b3u;
  return value;
}

// What a connection or an item of a set holds: the objects of the NIB by
// their position, everything else by a hash of its content.
class Signatures {
public:
  Signatures(const NibArchive &archive, const std::vector<size_t> &objects)
      : archive(archive), done(archive.objects.size()),
        open(archive.objects.size()), results(archive.objects.size()) {
    for (size_t i = 0; i < objects.size(); ++i)
      positions.emplace(objects[i], i);
  }

  std::string get(size_t object) {
    const auto position = positions.find(object);
    return position != positions.end() ? "@" + std::to_string(position->second)
                                       : describe(object);
  }

private:
  // Without recursion, and each object once. An object that is being described
  // counts as "^".
  const std::string &describe(size_t root) {
    std::vector<size_t> stack(1, root);
    while (!stack.empty()) {
      const size_t object = stack.back();
      if (done[object]) {
        stack.pop_back();
        continue;
      }
      open[object] = true;
      bool waits = false;
      for (const NibArchive::Value &value : archive.objects[object].values) {
        if (value.type != NibArchive::OBJECT ||
            positions.count(value.integer) || done[value.integer] ||
            open[value.integer])
          continue;
        stack.push_back(value.integer);
        waits = true;
      }
      if (waits)
        continue;

      std::string text = getClass(archive, object);
      for (const NibArchive::Value &value : archive.objects[object].values) {
        std::string part = archive.keys[value.key] + "=" +
                           std::to_string(value.type) + ":";
        if (value.type != NibArchive::OBJECT)
          part += std::to_string(value.integer) + "," +
                  std::to_string(value.number) + "," +
                  util::toString(value.data);
        else if (positions.count(value.integer))
          part += "@" + std::to_string(positions[value.integer]);
        else
          part += done[value.integer] ? results[value.integer] : "^";
        text += " " + std::to_string(part.size()) + " " + part;
      }
      results[object] = std::to_string(hash(text));
      done[object] = true;
      stack.pop_back();
    }
    return results[root];
  }

  const NibArchive &archive;
  std::map<size_t, size_t> positions;
  std::vector<bool> done, open;
  std::vector<std::string> results;
};

// How many values refer to each object.
std::vector<size_t> countReferences(const NibArchive &archive) {
  std::vector<size_t> counts(archive.objects.size());
  for (const NibArchive::Object &object : archive.objects)
    for (const NibArchive::Value &value : object.values)
      if (value.type == NibArchive::OBJECT)
        ++counts[value.integer];
  return counts;
}

// Whether the items of 'list' may be put into another order: it is a list, and
// no other object refers to it, whose order could matter. A set has none.
bool isSortable(const NibArchive &archive, size_t list,
                const std::vector<size_t> &references) {
  if (list == SIZE_MAX || !isList(getClass(archive, list)))
    return false;
  return getClass(archive, list) == "NSSet" || references[list] == 1;
}

// Sorts each run of items of one class, only the runs of 'only' if that is
// not null; a 'set' as a whole.
// What may change its place only among its own kind: the class, and of a plain
// connector the label. A label has the priority of early decoding in it, which
// Apple's ibtool keeps in decreasing order.
std::string getSortKind(const NibArchive &archive, size_t object) {
  std::string kind = getClass(archive, object);
  if (kind == "NSNibConnector")
    kind += "/" + getText(archive, follow(archive, object, "NSLabel"));
  return kind;
}

void sortItems(NibArchive &archive, size_t list, Signatures &signatures,
               const char *only, Sorting &sorting, bool set = false) {
  std::vector<size_t> items = getItems(archive, list);
  const std::vector<size_t> before = items;
  for (size_t start = 0; start < items.size();) {
    size_t end = start;
    while (end < items.size() &&
           (set || getSortKind(archive, items[end]) ==
                       getSortKind(archive, items[start])))
      ++end;
    if (!only || getClass(archive, items[start]) == only) {
      std::vector<std::pair<std::string, size_t>> sorted;
      for (size_t i = start; i < end; ++i)
        sorted.emplace_back(signatures.get(items[i]), items[i]);
      std::sort(sorted.begin(), sorted.end());
      for (size_t i = start; i < end; ++i) {
        items[i] = sorted[i - start].second;
        if (i > start && sorted[i - start].first == sorted[i - start - 1].first
            && items[i] != items[i - 1])
          sorting.distinct = false;
      }
    }
    start = end;
  }
  if (items != before) {
    setItems(archive, list, items);
    sorting.permuted = true;
  }
}

// Whether the connections of 'list' stand in that order in the list of ids.
bool isFollowed(const NibArchive &archive, size_t list, size_t ids) {
  if (list == SIZE_MAX || ids == SIZE_MAX)
    return true;
  const std::vector<size_t> connections = getItems(archive, list);
  const std::vector<size_t> keys = getItems(archive, ids);
  const std::set<size_t> wanted(connections.begin(), connections.end());
  const std::set<size_t> have(keys.begin(), keys.end());
  std::vector<size_t> first, second;
  for (const size_t key : keys)
    if (wanted.count(key))
      first.push_back(key);
  for (const size_t connection : connections)
    if (have.count(connection))
      second.push_back(connection);
  return first == second;
}

// Gives the connections in the list of ids the order they have in 'list'; the
// ids belong to the positions.
void followOrder(NibArchive &archive, size_t list, size_t ids) {
  if (list == SIZE_MAX || ids == SIZE_MAX)
    return;
  const std::vector<size_t> connections = getItems(archive, list);
  const std::set<size_t> wanted(connections.begin(), connections.end());
  std::vector<size_t> keys = getItems(archive, ids);
  const std::set<size_t> have(keys.begin(), keys.end());
  size_t next = 0;
  for (size_t &key : keys) {
    if (!wanted.count(key))
      continue;
    while (next < connections.size() && !have.count(connections[next]))
      ++next;
    if (next < connections.size())
      key = connections[next++];
  }
  setItems(archive, ids, keys);
}

// The number that each object gets.
std::vector<uint32_t> getNumbers(const NibArchive &archive) {
  std::vector<uint32_t> numbers(archive.objects.size(), UINT32_MAX);
  std::vector<size_t> stack, next;
  uint32_t count = 0;
  const auto visit = [&](size_t object) {
    if (numbers[object] != UINT32_MAX)
      return;
    numbers[object] = count++;
    stack.push_back(object);
    next.push_back(0);
  };
  visit(0);
  while (!stack.empty()) {
    const size_t object = stack.back();
    if (next.back() == archive.objects[object].values.size()) {
      stack.pop_back();
      next.pop_back();
      continue;
    }
    const NibArchive::Value &value =
        archive.objects[object].values[next.back()++];
    if (value.type == NibArchive::OBJECT &&
        !isConditional(archive, object, archive.keys[value.key]))
      visit(value.integer);
  }
  // Objects that nothing reaches keep their place at the end.
  for (uint32_t &number : numbers)
    if (number == UINT32_MAX)
      number = count++;
  return numbers;
}

const size_t MaxDepth = 8; // of embedded archives

bool load(const util::Bytes &data, size_t depth, Tree &tree,
          std::string &error) {
  if (!resources::parseNibArchive(data, tree.archive, error))
    return false;
  const NibArchive &archive = tree.archive;
  if (archive.objects.empty()) {
    error = "an archive without objects";
    return false;
  }
  for (size_t i = 0; i < archive.objects.size(); ++i) {
    const std::string &name = getClass(archive, i);
    if (const char *const key = getSwapperKey(name)) {
      if (!hasOriginalClass(archive, i, key)) {
        error = "a " + name + " without its original class";
        return false;
      }
    }
    if (name != "NSNib" && name != "UINib")
      continue;
    const size_t object = follow(
        archive, i, name == "NSNib" ? "NSNibFileData" : "archiveData");
    if (object == SIZE_MAX || tree.embedded.count(object))
      continue;
    const NibArchive::Value *bytes = findValue(archive, object, "NS.bytes");
    if (!bytes || bytes->type != NibArchive::DATA) {
      error = name + " without its archive";
      return false;
    }
    if (depth == MaxDepth) {
      error = "archives are embedded too deep";
      return false;
    }
    std::shared_ptr<Tree> inner = std::make_shared<Tree>();
    if (!load(bytes->data, depth + 1, *inner, error))
      return false;
    tree.embedded[object] = inner;
  }
  return true;
}

Tree copy(const Tree &tree) {
  Tree result{tree.archive, {}};
  for (const auto &entry : tree.embedded)
    result.embedded[entry.first] =
        std::make_shared<Tree>(copy(*entry.second));
  return result;
}

} // unnamed namespace

bool isNibArchive(const util::Bytes &data) {
  return data.size() >= 10 && !std::memcmp(data.data(), "NIBArchive", 10);
}

bool loadTree(const util::Bytes &data, Tree &tree, std::string &error) {
  tree = Tree();
  return load(data, 0, tree, error);
}

util::Bytes writeTree(const Tree &tree) {
  NibArchive archive = tree.archive;
  for (const auto &entry : tree.embedded) {
    const util::Bytes inner = writeTree(*entry.second);
    for (NibArchive::Value &value : archive.objects[entry.first].values)
      if (archive.keys[value.key] == "NS.bytes")
        value.data = inner;
  }
  util::Bytes data;
  std::string error;
  resources::writeNibArchive(archive, data, error);
  return data;
}

bool canRebuild(const Tree &tree, const std::string &runtime,
                std::string &error) {
  util::Bytes rebuilt;
  Tree ours = copy(tree), again;
  if (!Rebuilder(tree, runtime).run(rebuilt, error) ||
      !loadTree(rebuilt, again, error))
    return false;
  sortTables(ours);
  sortTables(again);
  return writeTree(ours) == writeTree(again);
}

void sortEmbeddedTables(Tree &tree) {
  for (auto &entry : tree.embedded)
    sortTables(*entry.second);
}

void sortConnections(Tree &tree, bool storyboard, Sorting &sorting,
                     bool embedded) {
  for (auto &entry : tree.embedded)
    sortConnections(*entry.second, storyboard, sorting, true);

  NibArchive &archive = tree.archive;
  if (archive.trailer.empty()) {
    const size_t data = follow(archive, 0, "IB.objectdata");
    if (data == SIZE_MAX)
      return;
    const size_t list = follow(archive, data, "NSConnections");
    const size_t accessibility =
        follow(archive, data, "NSAccessibilityConnectors");
    const size_t ids = follow(archive, data, "NSOidsKeys");
    const size_t accessibilityIds =
        follow(archive, data, "NSAccessibilityOidsKeys");
    if (!isFollowed(archive, list, ids) ||
        !isFollowed(archive, accessibility, accessibilityIds)) {
      sorting.keysFollow = false;
      return;
    }
    Signatures signatures(
        archive,
        getItems(archive, follow(archive, data, "NSObjectsKeys")));
    const std::vector<size_t> references = countReferences(archive);
    // A list of connections and its list of ids change together or not.
    const auto sort = [&](size_t list, size_t ids, const char *only) {
      if (!isSortable(archive, list, references) ||
          (ids != SIZE_MAX && !isSortable(archive, ids, references)))
        return;
      sortItems(archive, list, signatures, only, sorting);
      followOrder(archive, list, ids);
    };
    sort(list, ids, storyboard ? nullptr : "NSNibConnector");
    sort(accessibility, accessibilityIds, nullptr);
    return;
  }

  const std::vector<size_t> objects =
      getItems(archive, follow(archive, 0, "UINibObjectsKey"));
  Signatures signatures(archive, objects);
  const std::vector<size_t> references = countReferences(archive);
  const auto sort = [&](size_t list, bool set) {
    if (isSortable(archive, list, references))
      sortItems(archive, list, signatures, nullptr, sorting, set);
  };
  for (size_t i = 0; i < archive.objects.size(); ++i) {
    // The destinations of an outlet collection of a XIB are in any order, as
    // is a set. Those of a storyboard follow the document.
    if (getClass(archive, i) == "NSSet")
      sort(i, true);
    if (!storyboard &&
        getClass(archive, i) == "UIRuntimeOutletCollectionConnection")
      sort(follow(archive, i, "UIDestination"), true);
  }
  // In an embedded NIB, that of a prototype, the order counts.
  const size_t connections = follow(archive, 0, "UINibConnectionsKey");
  if (!embedded && isSortable(archive, connections, references)) {
    // Apple's ibtool writes several outlet collections of a NIB in an order
    // that changes from run to run.
    const bool permuted = sorting.permuted;
    sorting.permuted = false;
    sortItems(archive, connections, signatures,
              "UIRuntimeOutletCollectionConnection", sorting);
    sorting.collections |= sorting.permuted;
    sorting.permuted = permuted;
  }
}

// The classes and keys that the objects use.
void findUsed(const NibArchive &archive, std::vector<bool> &classes,
              std::vector<bool> &keys) {
  classes.assign(archive.classes.size(), false);
  keys.assign(archive.keys.size(), false);
  for (const NibArchive::Object &object : archive.objects) {
    classes[object.classIndex] = true;
    for (const NibArchive::Value &value : object.values)
      keys[value.key] = true;
  }
  for (size_t i = 0; i < classes.size(); ++i)
    if (classes[i])
      for (const uint32_t fallback : archive.classes[i].fallbacks)
        classes[fallback] = true;
}

// Drops the classes and keys of the tables that are not marked.
void keepEntries(NibArchive &archive, const std::vector<bool> &classes,
                 const std::vector<bool> &keys) {
  std::vector<uint32_t> classAt(classes.size()), keyAt(keys.size());
  std::vector<NibArchive::Class> usedClasses;
  std::vector<std::string> usedKeys;
  for (size_t i = 0; i < classes.size(); ++i) {
    classAt[i] = static_cast<uint32_t>(usedClasses.size());
    if (classes[i])
      usedClasses.push_back(archive.classes[i]);
  }
  for (size_t i = 0; i < keys.size(); ++i) {
    keyAt[i] = static_cast<uint32_t>(usedKeys.size());
    if (keys[i])
      usedKeys.push_back(archive.keys[i]);
  }
  for (NibArchive::Class &entry : usedClasses)
    for (uint32_t &fallback : entry.fallbacks)
      fallback = classAt[fallback];
  for (NibArchive::Object &object : archive.objects) {
    object.classIndex = classAt[object.classIndex];
    for (NibArchive::Value &value : object.values)
      value.key = keyAt[value.key];
  }
  archive.classes.swap(usedClasses);
  archive.keys.swap(usedKeys);
}

// The "NSICC" value of an NSColorSpace, or null.
const NibArchive::Value *findProfile(const NibArchive &archive,
                                     size_t object) {
  return getClass(archive, object) == "NSColorSpace"
             ? findValue(archive, object, "NSICC")
             : nullptr;
}

// What Apple's tool writes for a profile: a data object with data that only
// color spaces refer to. Nothing else may go.
std::vector<bool> findProfileData(const NibArchive &archive) {
  std::vector<size_t> uses(archive.objects.size());
  for (size_t i = 0; i < archive.objects.size(); ++i) {
    const NibArchive::Value *value = findProfile(archive, i);
    if (value && value->type == NibArchive::OBJECT)
      ++uses[value->integer];
  }
  const std::vector<size_t> references = countReferences(archive);
  std::vector<bool> profiles(archive.objects.size());
  for (size_t i = 1; i < archive.objects.size(); ++i) {
    const std::string &name = getClass(archive, i);
    const NibArchive::Value *bytes = findValue(archive, i, "NS.bytes");
    profiles[i] = uses[i] && uses[i] == references[i] &&
                  (name == "NSData" || name == "NSMutableData") && bytes &&
                  bytes->type == NibArchive::DATA && !bytes->data.empty();
  }
  return profiles;
}

bool hasColorProfile(const Tree &tree) {
  for (const auto &entry : tree.embedded)
    if (hasColorProfile(*entry.second))
      return true;
  for (size_t i = 0; i < tree.archive.objects.size(); ++i)
    if (findProfile(tree.archive, i))
      return true;
  return false;
}

bool removeColorProfiles(Tree &tree) {
  bool removed = false;
  for (auto &entry : tree.embedded)
    removed = removeColorProfiles(*entry.second) || removed;

  NibArchive &archive = tree.archive;
  const std::vector<bool> profile = findProfileData(archive);
  if (std::find(profile.begin(), profile.end(), true) == profile.end())
    return removed;

  std::vector<bool> classesBefore, keysBefore;
  findUsed(archive, classesBefore, keysBefore);

  std::vector<size_t> at(archive.objects.size());
  std::vector<NibArchive::Object> objects;
  for (size_t i = 0; i < archive.objects.size(); ++i) {
    at[i] = objects.size();
    if (profile[i])
      continue;
    NibArchive::Object object = archive.objects[i];
    const NibArchive::Value *value = findProfile(archive, i);
    if (value && value->type == NibArchive::OBJECT && profile[value->integer])
      object.values.erase(object.values.begin() +
                          (value - archive.objects[i].values.data()));
    objects.push_back(object);
  }
  for (NibArchive::Object &object : objects)
    for (NibArchive::Value &value : object.values)
      if (value.type == NibArchive::OBJECT)
        value.integer = static_cast<int64_t>(at[value.integer]);
  archive.objects.swap(objects);

  // Only the entries that the profiles alone used go.
  std::vector<bool> classes, keys;
  findUsed(archive, classes, keys);
  for (size_t i = 0; i < classes.size(); ++i)
    classes[i] = classes[i] || !classesBefore[i];
  for (size_t i = 0; i < keys.size(); ++i)
    keys[i] = keys[i] || !keysBefore[i];
  keepEntries(archive, classes, keys);

  std::map<size_t, std::shared_ptr<Tree>> embedded;
  for (const auto &entry : tree.embedded)
    embedded[at[entry.first]] = entry.second;
  tree.embedded.swap(embedded);
  return true;
}

bool isNumbered(const Tree &tree) {
  for (const auto &entry : tree.embedded)
    if (!isNumbered(*entry.second))
      return false;
  const std::vector<uint32_t> numbers = getNumbers(tree.archive);
  for (size_t i = 0; i < numbers.size(); ++i)
    if (numbers[i] != i)
      return false;
  return true;
}

void renumber(Tree &tree) {
  NibArchive &archive = tree.archive;
  const std::vector<uint32_t> numbers = getNumbers(archive);
  std::vector<NibArchive::Object> objects(archive.objects.size());
  for (size_t i = 0; i < objects.size(); ++i) {
    objects[numbers[i]] = archive.objects[i];
    for (NibArchive::Value &value : objects[numbers[i]].values)
      if (value.type == NibArchive::OBJECT)
        value.integer = numbers[value.integer];
  }
  archive.objects.swap(objects);

  std::map<size_t, std::shared_ptr<Tree>> embedded;
  for (const auto &entry : tree.embedded) {
    renumber(*entry.second);
    embedded[numbers[entry.first]] = entry.second;
  }
  tree.embedded.swap(embedded);
}

bool isUUID(const std::string &text) {
  if (text.size() != 36)
    return false;
  for (size_t i = 0; i < text.size(); ++i) {
    const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
    if (dash ? text[i] != '-'
             : !std::strchr("0123456789ABCDEFabcdef", text[i]) || !text[i])
      return false;
  }
  return true;
}

std::vector<size_t> findUUIDs(const NibArchive &archive) {
  // How many of the references to each string are the UUID of a controller.
  std::map<size_t, size_t> uses;
  for (size_t i = 0; i < archive.objects.size(); ++i) {
    const size_t text =
        follow(archive, i, "uniqueIdentifierForStoryboardCompilation");
    if (text != SIZE_MAX)
      ++uses[text];
  }
  const std::vector<size_t> references = countReferences(archive);
  std::vector<size_t> found;
  for (const auto &use : uses)
    if (use.second == references[use.first] &&
        isUUID(getText(archive, use.first)))
      found.push_back(use.first);
  return found;
}

Paths::Paths(const NibArchive &archive)
    : root(getClass(archive, 0)), steps(archive.objects.size(), Step{0, ""}) {
  std::vector<size_t> queue(1, 0);
  std::vector<bool> visited(archive.objects.size());
  visited[0] = true;
  for (size_t at = 0; at < queue.size(); ++at) {
    const size_t object = queue[at];
    size_t item = 0;
    for (const NibArchive::Value &value : archive.objects[object].values) {
      std::string key = archive.keys[value.key];
      if (key == "UINibEncoderEmptyKey")
        key = "[" + std::to_string(item++) + "]";
      if (value.type != NibArchive::OBJECT || visited[value.integer])
        continue;
      visited[value.integer] = true;
      steps[value.integer] = Step{object, key};
      queue.push_back(value.integer);
    }
  }
}

std::string Paths::get(size_t object) const {
  const size_t maxSteps = 30;
  std::vector<const std::string *> keys;
  // The steps lead back to the root; one that nothing reaches stays there.
  for (; object && keys.size() < maxSteps; object = steps[object].from)
    keys.push_back(&steps[object].key);
  std::string path = keys.size() < maxSteps ? root : "...";
  for (size_t i = keys.size(); i > 0; --i)
    path += "." + *keys[i - 1];
  return path;
}

} // namespace harness
