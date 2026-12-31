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

#include "common/formats/resources/object-graph.h"

#include <cfloat>
#include <cmath>
#include <set>
#include <utility>

namespace resources {

namespace {

bool isAmong(const std::string &name, const char *const *names, size_t count) {
  for (size_t i = 0; i < count; ++i)
    if (name == names[i])
      return true;
  return false;
}

const char *const ListClasses[] = {"NSArray", "NSMutableArray", "NSSet",
                                   "NSMutableSet", "NSOrderedSet"};
const char *const DictionaryClasses[] = {"NSDictionary",
                                         "NSMutableDictionary"};

// The parts of 'text' between the separators; also empty ones.
std::vector<std::string> split(const std::string &text, char separator) {
  std::vector<std::string> parts;
  for (size_t start = 0;;) {
    const size_t end = text.find(separator, start);
    parts.push_back(text.substr(start, end - start));
    if (end == std::string::npos)
      return parts;
    start = end + 1;
  }
}

bool parseKey(const std::string &text, KeyRule &key) {
  const size_t colon = text.rfind(':');
  if (colon == std::string::npos || !colon)
    return false;

  std::string type = text.substr(colon + 1);
  key.name = text.substr(0, colon);
  key.conditional = type.size() == 2 && type[1] == '~';
  if (key.conditional)
    type.resize(1);
  if (type.size() != 1)
    return false;

  // In the order of ValueType.
  const size_t index = std::string("ibfdDr").find(type[0]);
  if (index == std::string::npos)
    return false;
  key.type = static_cast<ValueType>(index);
  return !key.conditional || key.type == REFERENCE;
}

} // unnamed namespace

bool ClassRules::parse(const char *const *classes, size_t count,
                       std::string &error) {
  if (!rules.empty()) {
    error = "the class rules are already read";
    return false;
  }
  std::map<std::string, ClassRule> read;

  for (size_t i = 0; i < count; ++i) {
    const std::vector<std::string> fields = split(classes[i], '\t');
    if (fields.size() != 4 || fields[0].empty() ||
        (fields[2] != "shared" && fields[2] != "number" &&
         fields[2] != "-")) {
      error = "damaged class rule " + std::to_string(i);
      return false;
    }

    ClassRule rule;
    rule.name = fields[0];
    if (fields[1] != "-")
      rule.fallbacks = split(fields[1], ',');
    for (const std::string &fallback : rule.fallbacks) {
      if (fallback.empty()) {
        error = "empty fallback class in the rule '" + rule.name + "'";
        return false;
      }
    }
    rule.byValue = fields[2] == "number";
    rule.shared = rule.byValue || fields[2] == "shared";

    std::set<std::string> names;
    for (const std::string &text : split(fields[3], ' ')) {
      KeyRule key;
      // A class without keys has an empty field.
      if (text.empty() && fields[3].empty())
        break;
      if (!parseKey(text, key) || !names.insert(key.name).second) {
        error = "damaged or repeated key in the rule '" + rule.name + "'";
        return false;
      }
      rule.keys.push_back(key);
    }

    if (!read.emplace(rule.name, rule).second) {
      error = "two rules '" + rule.name + "'";
      return false;
    }
  }

  rules.swap(read);
  return true;
}

const ClassRule *ClassRules::find(const std::string &name) const {
  const auto at = rules.find(name);
  return at == rules.end() ? nullptr : &at->second;
}

bool Object::isOwn(const Object *object) const {
  return &object->graph == &graph;
}

Object::Member *Object::add(const std::string &key, ValueType type,
                            ValueType other) {
  if (discarded)
    return nullptr;

  if (kind == LIST || kind == DICTIONARY) {
    graph.fail("'" + className + "' has no keys");
    return nullptr;
  }

  size_t index = 0;
  while (index < rule->keys.size() && rule->keys[index].name != key)
    ++index;
  if (index == rule->keys.size()) {
    graph.fail("'" + rule->name + "' has no key '" + key + "'");
    return nullptr;
  }

  if (rule->keys[index].type != type && rule->keys[index].type != other) {
    graph.fail("wrong type for the key '" + key + "' of '" + rule->name + "'");
    return nullptr;
  }

  for (const Member &member : members) {
    if (member.key == index) {
      graph.fail("key '" + key + "' of '" + rule->name + "' set twice");
      return nullptr;
    }
  }

  members.push_back(Member{index, 0, 0, util::Bytes(), nullptr});
  return &members.back();
}

void Object::setInteger(const std::string &key, int64_t value) {
  if (Member *member = add(key, INTEGER, INTEGER))
    member->integer = value;
}

void Object::setBoolean(const std::string &key, bool value) {
  if (Member *member = add(key, BOOLEAN, BOOLEAN))
    member->integer = value;
}

void Object::setNumber(const std::string &key, double value) {
  Member *member = add(key, FLOAT, DOUBLE);
  if (!member)
    return;
  if (rule->keys[member->key].type == FLOAT) {
    if (std::isfinite(value) && std::fabs(value) > FLT_MAX) {
      graph.fail("number too large for the key '" + key + "' of '" +
                 rule->name + "'");
      members.pop_back();
      return;
    }
    // As the archive has it, so that equal numbers there are equal here.
    value = static_cast<float>(value);
  }
  member->number = value;
}

void Object::setData(const std::string &key, util::Bytes value) {
  if (Member *member = add(key, DATA, DATA))
    member->data = std::move(value);
}

void Object::setObject(const std::string &key, Object *value) {
  if (!discarded && value && !isOwn(value)) {
    graph.fail("object of another graph");
    return;
  }
  if (Member *member = add(key, REFERENCE, REFERENCE))
    member->object = value;
}

void Object::append(Object *item) {
  if (discarded)
    return;
  if (kind != LIST)
    graph.fail("'" + className + "' is not a list");
  else if (!item)
    graph.fail("null item in a list");
  else if (!isOwn(item))
    graph.fail("object of another graph");
  else
    items.push_back(item);
}

void Object::append(Object *key, Object *value) {
  if (discarded)
    return;
  if (kind != DICTIONARY)
    graph.fail("'" + className + "' is not a dictionary");
  else if (!key || !value)
    graph.fail("null item in a dictionary");
  else if (!isOwn(key) || !isOwn(value))
    graph.fail("object of another graph");
  else {
    items.push_back(key);
    items.push_back(value);
  }
}

Graph::Graph(const ClassRules &rules, size_t maxObjects)
    : rules(rules), maxObjects(maxObjects) {}

void Graph::fail(const std::string &message) {
  if (error.empty())
    error = message;
}

Object *Graph::create(Object::Kind kind, const std::string &className,
                      const ClassRule *rule) {
  if (objects.size() >= maxObjects) {
    fail("too many objects");
  } else {
    objects.emplace_back(new Object(*this, kind, className, rule));
    return objects.back().get();
  }

  if (!spare) {
    spare.reset(new Object(*this, kind, className, rule));
    spare->discarded = true;
  }
  return spare.get();
}

Object *Graph::createKeyed(Object::Kind kind, const std::string &className,
                           const std::string &ruleName) {
  const ClassRule *rule = rules.find(ruleName);
  if (!rule)
    fail("unknown class rule '" + ruleName + "'");

  Object *object = create(kind, className, rule);
  if (!rule)
    object->discarded = true;
  return object;
}

Object *Graph::make(const std::string &className, const std::string &rule) {
  return createKeyed(Object::KEYED, className, rule);
}

Object *Graph::text(const std::string &className, const std::string &text) {
  Object *object = createKeyed(Object::TEXT, className, className);
  object->setData("NS.bytes", util::toBytes(text));
  return object;
}

Object *Graph::integer(int64_t value) {
  Object *object = createKeyed(Object::NUMBER, "NSNumber", "NSNumber");
  object->setInteger("NS.intval", value);
  return object;
}

Object *Graph::boolean(bool value) {
  Object *object = createKeyed(Object::NUMBER, "NSNumber", "NSNumber");
  object->setBoolean("NS.boolval", value);
  return object;
}

Object *Graph::real(double value) {
  Object *object = createKeyed(Object::NUMBER, "NSNumber", "NSNumber");
  object->setNumber("NS.dblval", value);
  return object;
}

Object *Graph::data(const std::string &className, const util::Bytes &bytes) {
  Object *object = createKeyed(Object::BYTES, className, className);
  object->setData("NS.bytes", bytes);
  return object;
}

Object *Graph::list(const std::string &className) {
  if (!isAmong(className, ListClasses,
               sizeof(ListClasses) / sizeof(*ListClasses)))
    fail("unknown list class '" + className + "'");
  return create(Object::LIST, className, nullptr);
}

Object *Graph::dictionary(const std::string &className) {
  if (!isAmong(className, DictionaryClasses,
               sizeof(DictionaryClasses) / sizeof(*DictionaryClasses)))
    fail("unknown dictionary class '" + className + "'");
  return create(Object::DICTIONARY, className, nullptr);
}

} // namespace resources
