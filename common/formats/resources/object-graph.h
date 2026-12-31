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

#ifndef OSXCROSS_COMMON_FORMATS_RESOURCES_OBJECT_GRAPH_H
#define OSXCROSS_COMMON_FORMATS_RESOURCES_OBJECT_GRAPH_H

// Objects as NSCoder sees them, before an encoder gives them numbers and
// turns them into an archive (nib-encoder.h): typed values, references,
// lists, dictionaries, strings, numbers and data.
//
// The keys of each class, their types and their order come from class rules,
// a table that is made from Apple's archives. Values can be set in any order.
// Lists (NSArray, NSMutableArray, NSSet, NSMutableSet, NSOrderedSet) and
// dictionaries (NSDictionary, NSMutableDictionary) need no rule.

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"

namespace resources {

enum ValueType { INTEGER, BOOLEAN, FLOAT, DOUBLE, DATA, REFERENCE };

struct KeyRule {
  std::string name;
  ValueType type;
  bool conditional; // nil if only such references lead to the target
};

struct ClassRule {
  std::string name;                   // of the rule: "NSTableView@10"
  std::vector<std::string> fallbacks; // for systems without the class
  bool shared;                        // equal objects are archived once
  bool byValue;                       // NSNumber: equal numbers are equal
  std::vector<KeyRule> keys;          // in the order of the archive
};

class ClassRules {
public:
  // One text for each class, with four fields separated by tabs: name,
  // fallback classes ("-" or separated by commas), "shared", "number" (shared
  // and equal by the numeric value) or "-", and the keys separated by spaces.
  // A key is "name:type", with the type i (integer), b (boolean), f (float),
  // d (double), D (data) or r (reference), and a "~" behind a conditional
  // reference.
  // Only once: the objects of a graph refer to the rules. A call that fails
  // leaves the rules empty.
  bool parse(const char *const *classes, size_t count, std::string &error);
  const ClassRule *find(const std::string &name) const;

private:
  std::map<std::string, ClassRule> rules;
};

class Graph;

class Object {
public:
  // Keyed archives store lists, texts, numbers and data in another form than
  // other objects.
  enum Kind { KEYED, LIST, DICTIONARY, TEXT, NUMBER, BYTES };

  // One value of an object that is not a list.
  struct Member {
    size_t key;             // index of the keys of the rule
    int64_t integer;        // INTEGER and BOOLEAN
    double number;          // FLOAT and DOUBLE
    util::Bytes data;       // DATA
    const Object *object;   // REFERENCE; null for nil
  };

  Object(const Object &) = delete;
  Object &operator=(const Object &) = delete;

  void setInteger(const std::string &key, int64_t value);
  void setBoolean(const std::string &key, bool value);
  void setNumber(const std::string &key, double value); // FLOAT or DOUBLE
  // By value: the bytes may be those of a member of this object.
  void setData(const std::string &key, util::Bytes value);
  void setObject(const std::string &key, Object *value); // null for nil
  void append(Object *item);                             // lists only
  void append(Object *key, Object *value);               // dictionaries only

  Kind getKind() const { return kind; }
  const std::string &getClassName() const { return className; }
  // Null for lists and dictionaries, and after a failed Graph::make().
  const ClassRule *getRule() const { return rule; }
  // In the order in which they were set.
  const std::vector<Member> &getMembers() const { return members; }
  // Of a list; of a dictionary, each key followed by its value.
  const std::vector<const Object *> &getItems() const { return items; }
  const Graph &getGraph() const { return graph; }

private:
  friend class Graph;

  Object(Graph &graph, Kind kind, const std::string &className,
         const ClassRule *rule)
      : graph(graph), kind(kind), className(className), rule(rule),
        discarded(false) {}

  // The new member of 'key', or null after recording what is wrong.
  Member *add(const std::string &key, ValueType type, ValueType other);
  bool isOwn(const Object *object) const;

  Graph &graph;
  Kind kind;
  std::string className;
  const ClassRule *rule;
  bool discarded; // stands for an object that could not be made
  std::vector<Member> members;
  std::vector<const Object *> items;
};

// Owns the objects of one archive. The class rules must outlive it.
class Graph {
public:
  static const size_t MaxObjects = 10000000;

  explicit Graph(const ClassRules &rules, size_t maxObjects = MaxObjects);
  Graph(const Graph &) = delete;
  Graph &operator=(const Graph &) = delete;

  // An object of class 'className' with the keys of 'rule'. They differ for a
  // class swapper and for old systems.
  Object *make(const std::string &className, const std::string &rule);
  // NSString, NSMutableString and other classes whose rule has "NS.bytes".
  Object *text(const std::string &className, const std::string &text);
  Object *integer(int64_t value); // NSNumber: integer(1) is not boolean(true)
  Object *boolean(bool value);
  Object *real(double value);
  Object *data(const std::string &className, const util::Bytes &bytes);
  Object *list(const std::string &className); // arrays and sets
  Object *dictionary(const std::string &className);

  // The first unknown rule or key, wrong type, key that was set twice or
  // object of another graph. A bug of the caller. The functions above give an
  // object in any case.
  const std::string &getError() const { return error; }
  const ClassRules &getRules() const { return rules; }

private:
  friend class Object;

  Object *create(Object::Kind kind, const std::string &className,
                 const ClassRule *rule);
  Object *createKeyed(Object::Kind kind, const std::string &className,
                      const std::string &rule);
  void fail(const std::string &message);

  const ClassRules &rules;
  size_t maxObjects;
  std::vector<std::unique_ptr<Object>> objects;
  std::unique_ptr<Object> spare; // given out above maxObjects
  std::string error;
};

} // namespace resources

#endif // OSXCROSS_COMMON_FORMATS_RESOURCES_OBJECT_GRAPH_H
