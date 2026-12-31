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

#include "common/formats/resources/nib-encoder.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <unordered_map>

#include "common/formats/resources/nib-archive.h"

namespace resources {

namespace {

// One value of an object as it goes into the archive, apart from the numbers
// of the keys and objects.
struct Entry {
  std::string key;
  NibArchive::Type type; // OBJECT also for a reference that may become NIL
  int64_t integer;
  double number;
  const util::Bytes *data;
  const Object *target;
  bool conditional;
};

Entry makeEntry(const std::string &key, NibArchive::Type type) {
  return Entry{key, type, 0, 0, nullptr, nullptr, false};
}

// The smallest signed type that holds the value; negative ones are int64.
NibArchive::Type getIntegerType(int64_t value) {
  if (value < 0)
    return NibArchive::INT64;
  if (value <= INT8_MAX)
    return NibArchive::INT8;
  if (value <= INT16_MAX)
    return NibArchive::INT16;
  if (value <= INT32_MAX)
    return NibArchive::INT32;
  return NibArchive::INT64;
}

void getListEntries(const Object &list, NibVariant variant,
                    std::vector<Entry> &entries) {
  const std::string &name = list.getClassName();
  // NSSet and NSOrderedSet of UIKit have numbered keys and no flag.
  const bool numbered = variant == NIB_UIKIT &&
                        (name == "NSSet" || name == "NSOrderedSet");

  if (!numbered)
    entries.push_back(makeEntry("NSInlinedValue", NibArchive::BOOL_TRUE));

  for (size_t i = 0; i < list.getItems().size(); ++i) {
    entries.push_back(makeEntry(numbered ? "NS.object." + std::to_string(i)
                                         : "UINibEncoderEmptyKey",
                                NibArchive::OBJECT));
    entries.back().target = list.getItems()[i];
  }
}

// The values of an object in the order of the archive.
std::vector<Entry> getEntries(const Object &object, NibVariant variant) {
  std::vector<Entry> entries;
  const ClassRule *rule = object.getRule();

  if (!rule) {
    getListEntries(object, variant, entries);
    return entries;
  }

  std::vector<const Object::Member *> members;
  for (const Object::Member &member : object.getMembers())
    members.push_back(&member);
  std::sort(members.begin(), members.end(),
            [](const Object::Member *a, const Object::Member *b) {
              return a->key < b->key;
            });

  for (const Object::Member *member : members) {
    const KeyRule &key = rule->keys[member->key];
    Entry entry = makeEntry(key.name, NibArchive::NIL);
    switch (key.type) {
    case INTEGER:
      entry.type = getIntegerType(member->integer);
      entry.integer = member->integer;
      break;
    case BOOLEAN:
      entry.type = member->integer ? NibArchive::BOOL_TRUE
                                   : NibArchive::BOOL_FALSE;
      break;
    case FLOAT:
    case DOUBLE:
      entry.type = key.type == FLOAT ? NibArchive::FLOAT : NibArchive::DOUBLE;
      entry.number = member->number;
      break;
    case DATA:
      entry.type = NibArchive::DATA;
      entry.data = &member->data;
      break;
    case REFERENCE:
      if (member->object) {
        entry.type = NibArchive::OBJECT;
        entry.target = member->object;
        entry.conditional = key.conditional;
      }
      break;
    }
    entries.push_back(entry);
  }

  return entries;
}

template <typename T> void appendRaw(std::string &out, const T &value) {
  out.append(reinterpret_cast<const char *>(&value), sizeof(value));
}

void appendText(std::string &out, const std::string &text) {
  appendRaw(out, text.size());
  out += text;
}

// Finds for each object of a shared class the one that stands for all equal
// ones.
class Sharing {
public:
  Sharing(const ClassRules &rules, NibVariant variant)
      : rules(rules), variant(variant) {}

  // Compares from the leaves up, without recursion.
  const Object *get(const Object *object) {
    if (!isShared(*object))
      return object;

    std::vector<const Object *> stack(1, object);
    std::set<const Object *> open;

    while (!stack.empty()) {
      const Object *top = stack.back();
      if (found.count(top)) {
        stack.pop_back();
        continue;
      }

      const std::vector<Entry> entries = getEntries(*top, variant);
      if (open.insert(top).second) {
        bool waiting = false;
        for (const Entry &entry : entries) {
          if (entry.target && isShared(*entry.target) &&
              !found.count(entry.target) && !open.count(entry.target)) {
            stack.push_back(entry.target);
            waiting = true;
          }
        }
        if (waiting)
          continue;
      }

      found[top] =
          pool.emplace(describe(*top, entries), top).first->second;
      stack.pop_back();
    }

    return found[object];
  }

private:
  bool isShared(const Object &object) const {
    const ClassRule *rule = rules.find(object.getClassName());
    return object.getRule() && rule && rule->shared;
  }

  // NSNumber's are equal by their value: 13.0 is the same object as 13, and
  // -0.0 the same as 0.
  static void useInteger(Entry &entry) {
    const double limit = 9007199254740992.0; // 2^53
    if (entry.key != "NS.dblval" || !(std::fabs(entry.number) <= limit) ||
        entry.number != std::floor(entry.number))
      return;
    entry.key = "NS.intval";
    entry.integer = static_cast<int64_t>(entry.number);
    entry.type = getIntegerType(entry.integer);
    entry.number = 0;
  }

  // Equal for objects whose archived values are equal. A reference within a
  // cycle of shared objects counts by the object itself.
  std::string describe(const Object &object,
                       const std::vector<Entry> &entries) const {
    std::string text;
    appendText(text, object.getClassName());
    for (Entry entry : entries) {
      if (object.getRule()->byValue)
        useInteger(entry);
      appendText(text, entry.key);
      appendRaw(text, entry.type);
      appendRaw(text, entry.integer);
      appendRaw(text, entry.number); // its bits: 0.0 is not -0.0
      if (entry.data)
        appendText(text, util::toString(*entry.data));
      if (entry.target) {
        const auto at = found.find(entry.target);
        appendRaw(text, at == found.end() ? entry.target : at->second);
      }
    }
    return text;
  }

  const ClassRules &rules;
  NibVariant variant;
  std::unordered_map<const Object *, const Object *> found;
  std::unordered_map<std::string, const Object *> pool;
};

// The index of 'name' in a table, which gets it if it is missing.
uint32_t getIndex(std::unordered_map<std::string, uint32_t> &indices,
                  const std::string &name, bool &added) {
  const auto result =
      indices.emplace(name, static_cast<uint32_t>(indices.size()));
  added = result.second;
  return result.first->second;
}

class Encoder {
public:
  Encoder(const ClassRules &rules, NibVariant variant)
      : rules(rules), variant(variant), sharing(rules, variant) {}

  // Depth first along the values, without recursion.
  void number(const Object &root) {
    struct Frame {
      std::vector<Entry> entries;
      size_t next;
    };
    std::vector<Frame> stack;

    const auto visit = [&](const Object *object) {
      object = sharing.get(object);
      if (numbers.emplace(object, static_cast<uint32_t>(order.size()))
              .second) {
        order.push_back(object);
        stack.push_back(Frame{getEntries(*object, variant), 0});
      }
    };

    visit(&root);
    while (!stack.empty()) {
      Frame &frame = stack.back();
      if (frame.next == frame.entries.size()) {
        stack.pop_back();
        continue;
      }
      const Entry &entry = frame.entries[frame.next++];
      if (entry.target && !entry.conditional)
        visit(entry.target);
    }
  }

  NibArchive build() {
    NibArchive archive;

    for (const Object *object : order) {
      NibArchive::Object out;
      out.classIndex = addClass(archive, object->getClassName());

      for (const Entry &entry : getEntries(*object, variant)) {
        NibArchive::Value value = NibArchive::Value();
        bool added = false;
        value.key = getIndex(keys, entry.key, added);
        if (added)
          archive.keys.push_back(entry.key);
        value.type = entry.type;
        value.integer = entry.integer;
        value.number = entry.number;
        if (entry.data)
          value.data = *entry.data;
        if (entry.target) {
          const auto at = numbers.find(sharing.get(entry.target));
          if (at == numbers.end())
            value.type = NibArchive::NIL;
          else
            value.integer = at->second;
        }
        out.values.push_back(std::move(value));
      }

      archive.objects.push_back(std::move(out));
    }

    addFallbacks(archive);
    if (variant == NIB_UIKIT)
      archive.trailer = {'L', 'N', 'E', 0};
    return archive;
  }

private:
  uint32_t addClass(NibArchive &archive, const std::string &name) {
    bool added = false;
    const uint32_t index = getIndex(classes, name, added);
    if (added)
      archive.classes.push_back(NibArchive::Class{name, {}});
    return index;
  }

  // The fallback classes come after the classes of the objects.
  void addFallbacks(NibArchive &archive) {
    for (size_t i = 0; i < archive.classes.size(); ++i) {
      const ClassRule *rule = rules.find(archive.classes[i].name);
      if (!rule)
        continue;
      std::vector<uint32_t> fallbacks;
      for (const std::string &name : rule->fallbacks)
        fallbacks.push_back(addClass(archive, name));
      archive.classes[i].fallbacks = fallbacks;
    }
  }

  const ClassRules &rules;
  NibVariant variant;
  Sharing sharing;
  std::vector<const Object *> order;
  std::unordered_map<const Object *, uint32_t> numbers;
  std::unordered_map<std::string, uint32_t> keys, classes;
};

} // unnamed namespace

bool encodeNib(const Graph &graph, const Object &root, NibVariant variant,
               util::Bytes &data, std::string &error) {
  data.clear();

  if (!graph.getError().empty()) {
    error = graph.getError();
    return false;
  }
  if (&root.getGraph() != &graph) {
    error = "object of another graph";
    return false;
  }

  Encoder encoder(graph.getRules(), variant);
  encoder.number(root);
  return writeNibArchive(encoder.build(), data, error);
}

} // namespace resources
