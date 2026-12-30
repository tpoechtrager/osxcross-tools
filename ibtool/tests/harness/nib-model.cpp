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

const resources::ClassRules &getRules() {
  // Without rules, nothing can be rebuilt, which the tests would see.
  static resources::ClassRules rules;
  std::string error;
  if (!rules.find("NSObject"))
    rules.parse(nib::AppKitClassRules, nib::AppKitClassRuleCount, error);
  return rules;
}

NibArchive parse(const util::Bytes &data) {
  NibArchive archive;
  std::string error;
  resources::parseNibArchive(data, archive, error);
  return archive;
}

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

bool isConditional(const NibArchive &archive, size_t object,
                   const std::string &key) {
  std::string name = getClass(archive, object);
  if (name == "NSClassSwapper")
    name = getText(archive,
                   follow(archive, object, "NSOriginalClassName"));
  if (const resources::ClassRule *rule = getRules().find(name)) {
    for (const resources::KeyRule &entry : rule->keys)
      if (entry.name == key)
        return entry.conditional;
    return false;
  }
  // The only one of UIKit, whose rules ibtool does not have yet.
  return name == "UINavigationItem" && key == "UINavigationBar";
}

class Rebuilder {
public:
  Rebuilder(const util::Bytes &data, const std::string &runtime)
      : archive(parse(data)), runtime(runtime), graph(getRules()),
        made(archive.objects.size(), nullptr) {}

  bool run(util::Bytes &data, std::string &error) {
    Object *root = get(0);
    if (!failure.empty()) {
      error = failure;
      return false;
    }
    return resources::encodeNib(graph, *root, resources::NIB_APPKIT, data,
                                error);
  }

private:
  Object *get(size_t index) {
    if (made[index])
      return made[index];

    const std::string &name = getClass(archive, index);
    const std::vector<NibArchive::Value> &values =
        archive.objects[index].values;
    const bool dictionary =
        name == "NSDictionary" || name == "NSMutableDictionary";
    if (dictionary || name == "NSArray" || name == "NSMutableArray" ||
        name == "NSSet" || name == "NSMutableSet" || name == "NSOrderedSet") {
      Object *object = made[index] =
          dictionary ? graph.dictionary(name) : graph.list(name);
      const std::vector<size_t> items = getItems(archive, index);
      for (size_t i = 0; i < items.size(); i += dictionary ? 2 : 1) {
        if (!dictionary)
          object->append(get(items[i]));
        else if (i + 1 < items.size())
          object->append(get(items[i]), get(items[i + 1]));
      }
      return object;
    }

    Object *object = nullptr;
    const NibArchive::Value *first = values.empty() ? nullptr : &values[0];
    std::string skipped;
    if (name == "NSString" || name == "NSMutableString" ||
        name == "NSLocalizableString") {
      object = graph.text(name, getText(archive, index));
      skipped = "NS.bytes";
    } else if (name == "NSNumber" && first) {
      const std::string &key = archive.keys[first->key];
      object = key == "NS.intval"    ? graph.integer(first->integer)
               : key == "NS.boolval" ? graph.boolean(first->type ==
                                                     NibArchive::BOOL_TRUE)
                                     : graph.real(first->number);
      skipped = key;
    } else {
      std::string rule = name;
      if (name == "NSClassSwapper")
        rule = getText(archive,
                       follow(archive, index, "NSOriginalClassName"));
      if (!runtime.empty() &&
          (rule == "NSTableView" || rule == "NSOutlineView"))
        rule += "@10";
      object = graph.make(name, rule);
    }
    made[index] = object;

    for (const NibArchive::Value &value : values) {
      const std::string &key = archive.keys[value.key];
      if (key == skipped)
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
      case NibArchive::DATA:
        if (isNibArchive(value.data)) {
          util::Bytes inner;
          if (!Rebuilder(value.data, runtime).run(inner, failure))
            break;
          object->setData(key, inner);
        } else {
          object->setData(key, value.data);
        }
        break;
      case NibArchive::NIL:
        object->setObject(key, nullptr);
        break;
      case NibArchive::OBJECT:
        object->setObject(key, get(value.integer));
        break;
      }
    }
    return object;
  }

  NibArchive archive;
  std::string runtime;
  resources::Graph graph;
  std::vector<Object *> made;
  std::string failure;
};

// The archive with its class and key table sorted by name.
util::Bytes sortTables(const util::Bytes &data) {
  NibArchive archive = parse(data);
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

  NibArchive sorted = archive;
  sorted.keys = keys;
  for (NibArchive::Class entry : archive.classes) {
    for (uint32_t &fallback : entry.fallbacks)
      fallback = at(classes, archive.classes[fallback].name);
    sorted.classes[at(classes, entry.name)] = entry;
  }
  for (NibArchive::Object &object : sorted.objects) {
    object.classIndex =
        at(classes, archive.classes[object.classIndex].name);
    for (NibArchive::Value &value : object.values) {
      value.key = at(keys, archive.keys[value.key]);
      if (value.type == NibArchive::DATA && isNibArchive(value.data))
        value.data = sortTables(value.data);
    }
  }

  util::Bytes out;
  std::string error;
  resources::writeNibArchive(sorted, out, error);
  return out;
}

// What a connection or an item of a set holds: the objects of the NIB by
// their position, everything else by its content.
class Signatures {
public:
  Signatures(const NibArchive &archive, const std::vector<size_t> &objects)
      : archive(archive) {
    for (size_t i = 0; i < objects.size(); ++i)
      positions.emplace(objects[i], i);
  }

  // An object of the NIB, such as the destination of an outlet collection,
  // counts by its position.
  std::string get(size_t object) {
    return describe(object, !positions.count(object));
  }

private:
  std::string describe(size_t object, bool top) {
    const auto position = positions.find(object);
    if (!top && position != positions.end())
      return "@" + std::to_string(position->second);
    if (std::find(open.begin(), open.end(), object) != open.end())
      return "^";
    open.push_back(object);

    std::vector<std::string> parts;
    for (const NibArchive::Value &value : archive.objects[object].values) {
      std::string text = archive.keys[value.key] + "=" +
                         std::to_string(value.type) + ":";
      if (value.type == NibArchive::OBJECT)
        text += describe(value.integer, false);
      else
        text += std::to_string(value.integer) + "," +
                std::to_string(value.number) + "," +
                util::toString(value.data);
      parts.push_back(text);
    }
    open.pop_back();
    std::string result = getClass(archive, object) + "(";
    for (const std::string &part : parts)
      result += std::to_string(part.size()) + " " + part;
    return result + ")";
  }

  const NibArchive &archive;
  std::map<size_t, size_t> positions;
  std::vector<size_t> open;
};

// Sorts each run of items of one class, only the runs of 'only' if that is
// not null; a 'set' as a whole. False if two different objects have the same
// signature.
bool sortItems(NibArchive &archive, size_t list, Signatures &signatures,
               const char *only, bool set = false) {
  std::vector<size_t> items = getItems(archive, list);
  for (size_t start = 0; start < items.size();) {
    size_t end = start;
    while (end < items.size() &&
           (set ||
            getClass(archive, items[end]) == getClass(archive, items[start])))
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
          return false;
      }
    }
    start = end;
  }
  if (list != SIZE_MAX)
    setItems(archive, list, items);
  return true;
}

// Gives the connections in the list of ids the order they have in 'list'; the
// ids belong to the positions.
void followOrder(NibArchive &archive, size_t list, size_t ids) {
  if (list == SIZE_MAX || ids == SIZE_MAX)
    return;
  const std::vector<size_t> connections = getItems(archive, list);
  const std::set<size_t> wanted(connections.begin(), connections.end());
  std::vector<size_t> keys = getItems(archive, ids);
  std::set<size_t> have(keys.begin(), keys.end());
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

} // unnamed namespace

bool isNibArchive(const util::Bytes &data) {
  return data.size() >= 10 && !std::memcmp(data.data(), "NIBArchive", 10);
}

bool canRebuild(const util::Bytes &data, const std::string &runtime,
                std::string &error) {
  util::Bytes rebuilt;
  if (!Rebuilder(data, runtime).run(rebuilt, error))
    return false;
  return sortTables(rebuilt) == sortTables(data);
}

bool sortConnections(NibArchive &archive, bool storyboard) {
  const bool uiKit = !archive.trailer.empty();
  for (NibArchive::Object &object : archive.objects)
    for (NibArchive::Value &value : object.values)
      if (value.type == NibArchive::DATA && isNibArchive(value.data)) {
        NibArchive inner = parse(value.data);
        if (!sortConnections(inner, storyboard))
          return false;
        renumber(inner);
        std::string error;
        util::Bytes data;
        resources::writeNibArchive(inner, data, error);
        value.data = data;
      }

  bool distinct = true;
  if (!uiKit) {
    const size_t data = follow(archive, 0, "IB.objectdata");
    if (data == SIZE_MAX)
      return true;
    const size_t list = follow(archive, data, "NSConnections");
    const size_t accessibility =
        follow(archive, data, "NSAccessibilityConnectors");
    Signatures signatures(
        archive,
        getItems(archive, follow(archive, data, "NSObjectsKeys")));
    distinct = sortItems(archive, list, signatures,
                         storyboard ? nullptr : "NSNibConnector") &&
               sortItems(archive, accessibility, signatures, nullptr);
    followOrder(archive, list, follow(archive, data, "NSOidsKeys"));
    followOrder(archive, accessibility,
                follow(archive, data, "NSAccessibilityOidsKeys"));
    return distinct;
  }

  const std::vector<size_t> objects =
      getItems(archive, follow(archive, 0, "UINibObjectsKey"));
  Signatures signatures(archive, objects);
  for (size_t i = 0; i < archive.objects.size(); ++i) {
    // The destinations of an outlet collection are in any order, as is a set.
    if (getClass(archive, i) == "NSSet")
      distinct =
          sortItems(archive, i, signatures, nullptr, true) && distinct;
    if (getClass(archive, i) == "UIRuntimeOutletCollectionConnection")
      distinct = sortItems(archive, follow(archive, i, "UIDestination"),
                           signatures, nullptr, true) &&
                 distinct;
  }
  if (storyboard)
    distinct = sortItems(archive, follow(archive, 0, "UINibConnectionsKey"),
                         signatures, nullptr) &&
               distinct;
  return distinct;
}

void renumber(NibArchive &archive) {
  std::vector<size_t> order, stack;
  std::vector<uint32_t> numbers(archive.objects.size(), UINT32_MAX);
  std::vector<size_t> next;
  const auto visit = [&](size_t object) {
    if (numbers[object] != UINT32_MAX)
      return;
    numbers[object] = static_cast<uint32_t>(order.size());
    order.push_back(object);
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
  for (size_t i = 0; i < numbers.size(); ++i)
    if (numbers[i] == UINT32_MAX) {
      numbers[i] = static_cast<uint32_t>(order.size());
      order.push_back(i);
    }

  std::vector<NibArchive::Object> objects;
  for (const size_t old : order) {
    objects.push_back(archive.objects[old]);
    for (NibArchive::Value &value : objects.back().values)
      if (value.type == NibArchive::OBJECT)
        value.integer = numbers[value.integer];
  }
  archive.objects.swap(objects);
}

std::vector<size_t> findUUIDs(const NibArchive &archive) {
  std::vector<size_t> found;
  for (size_t i = 0; i < archive.objects.size(); ++i) {
    const size_t text =
        follow(archive, i, "uniqueIdentifierForStoryboardCompilation");
    if (text != SIZE_MAX &&
        std::find(found.begin(), found.end(), text) == found.end())
      found.push_back(text);
  }
  return found;
}

std::vector<std::string> getPaths(const NibArchive &archive) {
  std::vector<std::string> paths(archive.objects.size());
  std::vector<size_t> queue(1, 0);
  paths[0] = getClass(archive, 0);
  for (size_t at = 0; at < queue.size(); ++at) {
    const size_t object = queue[at];
    size_t item = 0;
    for (const NibArchive::Value &value : archive.objects[object].values) {
      std::string key = archive.keys[value.key];
      if (key == "UINibEncoderEmptyKey")
        key = "[" + std::to_string(item++) + "]";
      if (value.type != NibArchive::OBJECT || !paths[value.integer].empty())
        continue;
      paths[value.integer] = paths[object] + "." + key;
      queue.push_back(value.integer);
    }
  }
  return paths;
}

} // namespace harness
