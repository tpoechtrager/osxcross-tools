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

// Object graphs (formats/resources/object-graph.h). Their archives are tested
// with the encoder (nib-encoder.cpp).

#include <string>

#include "common/formats/resources/nib-encoder.h"
#include "test-framework/test.h"

namespace {

using resources::ClassRules;
using resources::Graph;
using resources::Object;

const char *const Rules[] = {
    "Item\tOld,Older\t-\tflag:b count:i size:f width:d blob:D next:r weak:r~",
    "NSData\t-\t-\tNS.bytes:D",
    "NSNumber\t-\tshared\tNS.boolval:b NS.dblval:d NS.intval:i",
    "NSString\t-\tshared\tNS.bytes:D",
    "Empty\t-\t-\t"};

ClassRules getRules() {
  ClassRules rules;
  std::string error;
  REQUIRE(rules.parse(Rules, sizeof(Rules) / sizeof(*Rules), error));
  return rules;
}

std::string parseError(const char *text) {
  ClassRules rules;
  std::string error;
  return rules.parse(&text, 1, error) ? "" : error;
}

// The error that 'use' causes, which the encoder gives too.
std::string graphError(void (*use)(Graph &graph, Object &item)) {
  const ClassRules rules = getRules();
  Graph graph(rules);
  Object *item = graph.make("Item", "Item");
  use(graph, *item);

  util::Bytes data;
  std::string error;
  CHECK_EQ(resources::encodeNib(graph, *item, resources::NIB_APPKIT, data,
                                error),
           graph.getError().empty());
  CHECK_EQ(error, graph.getError());
  return graph.getError();
}

} // unnamed namespace

TEST("class rules are read") {
  const ClassRules rules = getRules();
  const resources::ClassRule *item = rules.find("Item");
  REQUIRE(item);
  CHECK(item->fallbacks == (std::vector<std::string>{"Old", "Older"}));
  CHECK(!item->shared);
  REQUIRE(item->keys.size() == 7);
  CHECK_EQ(item->keys[2].name, "size");
  CHECK_EQ(item->keys[2].type, resources::FLOAT);
  CHECK_EQ(item->keys[3].type, resources::DOUBLE);
  CHECK_EQ(item->keys[4].type, resources::DATA);
  CHECK(!item->keys[5].conditional);
  CHECK_EQ(item->keys[6].type, resources::REFERENCE);
  CHECK(item->keys[6].conditional);
  CHECK(rules.find("NSString")->shared);
  CHECK(rules.find("Empty")->keys.empty());
  CHECK(!rules.find("Old"));
}

TEST("damaged class rules are refused") {
  CHECK_EQ(parseError("A\t-\t-"), "damaged class rule 0");
  CHECK_EQ(parseError("\t-\t-\ta:i"), "damaged class rule 0");
  CHECK_EQ(parseError("A\t-\tyes\ta:i"), "damaged class rule 0");
  CHECK_EQ(parseError("A\tB,\t-\ta:i"),
           "empty fallback class in the rule 'A'");
  for (const char *keys : {"a", ":i", "a:x", "a:ii", "a:i~", "a:i ", "a:i a:b"})
    CHECK_EQ(parseError((std::string("A\t-\t-\t") + keys).c_str()),
             "damaged or repeated key in the rule 'A'");

  const char *const twice[] = {"A\t-\t-\ta:i", "A\t-\t-\ta:i"};
  ClassRules rules;
  std::string error;
  CHECK(!rules.parse(twice, 2, error));
  CHECK_EQ(error, "two rules 'A'");
}

TEST("an unknown rule or key is an error") {
  CHECK_EQ(graphError([](Graph &graph, Object &) { graph.make("A", "Item2"); }),
           "unknown class rule 'Item2'");
  CHECK_EQ(graphError([](Graph &graph, Object &) { graph.text("Text", ""); }),
           "unknown class rule 'Text'");
  CHECK_EQ(graphError([](Graph &graph, Object &) {
             graph.data("Item", util::Bytes());
           }),
           "'Item' has no key 'NS.bytes'");
  CHECK_EQ(graphError([](Graph &, Object &item) { item.setInteger("a", 1); }),
           "'Item' has no key 'a'");
  // An object that could not be made takes values without a second error.
  CHECK_EQ(graphError([](Graph &graph, Object &item) {
             Object *object = graph.make("A", "A");
             object->setInteger("a", 1);
             object->append(&item);
             item.setObject("next", object);
           }),
           "unknown class rule 'A'");
}

TEST("a value of the wrong type is an error") {
  const char *const count = "wrong type for the key 'count' of 'Item'";
  CHECK_EQ(graphError([](Graph &, Object &item) {
             item.setBoolean("count", true);
           }),
           count);
  CHECK_EQ(graphError([](Graph &, Object &item) {
             item.setNumber("count", 1);
           }),
           count);
  CHECK_EQ(graphError([](Graph &, Object &item) {
             item.setData("count", util::Bytes());
           }),
           count);
  CHECK_EQ(graphError([](Graph &, Object &item) {
             item.setObject("count", nullptr);
           }),
           count);
  CHECK_EQ(graphError([](Graph &, Object &item) {
             item.setInteger("flag", 1);
           }),
           "wrong type for the key 'flag' of 'Item'");
  CHECK_EQ(graphError([](Graph &, Object &item) {
             item.setNumber("size", 1e40);
           }),
           "number too large for the key 'size' of 'Item'");
  CHECK_EQ(graphError([](Graph &, Object &item) {
             item.setNumber("width", 1e40);
           }),
           "");
}

TEST("a key that is set twice is an error") {
  CHECK_EQ(graphError([](Graph &, Object &item) {
             item.setInteger("count", 1);
             item.setInteger("count", 1);
           }),
           "key 'count' of 'Item' set twice");
}

TEST("an object of another graph is an error") {
  static const ClassRules Other = getRules();
  static Graph otherGraph(Other);
  static Object *foreign = otherGraph.make("Item", "Item");

  CHECK_EQ(graphError([](Graph &, Object &item) {
             item.setObject("next", foreign);
           }),
           "object of another graph");
  CHECK_EQ(graphError([](Graph &graph, Object &) {
             graph.list("NSArray")->append(foreign);
           }),
           "object of another graph");
  CHECK_EQ(graphError([](Graph &graph, Object &item) {
             graph.dictionary("NSDictionary")->append(&item, foreign);
           }),
           "object of another graph");

  Graph graph(Other);
  util::Bytes data;
  std::string error;
  CHECK(!resources::encodeNib(graph, *foreign, resources::NIB_APPKIT, data,
                              error));
  CHECK_EQ(error, "object of another graph");
}

TEST("lists take items, dictionaries take pairs and neither has keys") {
  CHECK_EQ(graphError([](Graph &graph, Object &) { graph.list("Item"); }),
           "unknown list class 'Item'");
  CHECK_EQ(graphError([](Graph &graph, Object &) {
             graph.dictionary("NSArray");
           }),
           "unknown dictionary class 'NSArray'");
  CHECK_EQ(graphError([](Graph &graph, Object &item) {
             graph.list("NSArray")->setObject("next", &item);
           }),
           "'NSArray' has no keys");
  CHECK_EQ(graphError([](Graph &, Object &item) { item.append(&item); }),
           "'Item' is not a list");
  CHECK_EQ(graphError([](Graph &, Object &item) { item.append(&item, &item); }),
           "'Item' is not a dictionary");
  CHECK_EQ(graphError([](Graph &graph, Object &item) {
             graph.dictionary("NSDictionary")->append(&item);
           }),
           "'NSDictionary' is not a list");
  CHECK_EQ(graphError([](Graph &graph, Object &) {
             graph.list("NSSet")->append(nullptr);
           }),
           "null item in a list");
  CHECK_EQ(graphError([](Graph &graph, Object &item) {
             graph.dictionary("NSDictionary")->append(&item, nullptr);
           }),
           "null item in a dictionary");
}

TEST("a graph has a limit of objects, and the first error stays") {
  const ClassRules rules = getRules();
  Graph graph(rules, 2);
  Object *item = graph.make("Item", "Item");
  graph.integer(1);
  CHECK_EQ(graph.getError(), "");

  Object *list = graph.list("NSArray");
  REQUIRE(list);
  CHECK_EQ(graph.getError(), "too many objects");
  list->append(item);
  CHECK(list->getItems().empty());
  item->setInteger("a", 1);
  CHECK_EQ(graph.getError(), "too many objects");
}

TEST("texts, numbers, data and lists are kinds of their own") {
  const ClassRules rules = getRules();
  Graph graph(rules);
  CHECK_EQ(graph.make("Item", "Item")->getKind(), Object::KEYED);
  CHECK_EQ(graph.text("NSString", "a")->getKind(), Object::TEXT);
  CHECK_EQ(graph.integer(1)->getKind(), Object::NUMBER);
  CHECK_EQ(graph.boolean(true)->getKind(), Object::NUMBER);
  CHECK_EQ(graph.real(0.5)->getKind(), Object::NUMBER);
  CHECK_EQ(graph.data("NSData", util::Bytes())->getKind(), Object::BYTES);
  CHECK_EQ(graph.list("NSSet")->getKind(), Object::LIST);
  CHECK_EQ(graph.dictionary("NSDictionary")->getKind(), Object::DICTIONARY);
  CHECK_EQ(graph.getError(), "");
}

TEST("class rules are read once, and graphs keep theirs") {
  ClassRules rules;
  std::string error;
  const char *const first[] = {"A\t-\t-\ta:i"};
  const char *const second[] = {"A\t-\t-\ta:b"};
  const char *const damaged[] = {"A\t-\t-\ta"};
  // A failed call leaves nothing behind.
  CHECK(!rules.parse(damaged, 1, error));
  CHECK(!rules.find("A"));
  REQUIRE(rules.parse(first, 1, error));

  Graph one(rules), two(rules);
  Object *a = one.make("A", "A");
  Object *b = two.make("A", "A");
  for (const char *const *classes : {second, damaged}) {
    CHECK(!rules.parse(classes, 1, error));
    CHECK_EQ(error, "the class rules are already read");
  }
  a->setInteger("a", 1);
  b->setInteger("a", 2);
  CHECK_EQ(one.getError(), "");
  CHECK_EQ(two.getError(), "");
}

TEST("data can be copied from one key of an object to another") {
  const char *const classes[] = {"A\t-\t-\ta:D b:D"};
  ClassRules rules;
  std::string error;
  REQUIRE(rules.parse(classes, 1, error));
  Graph graph(rules);
  Object *object = graph.make("A", "A");
  object->setData("a", util::toBytes("bytes"));
  // The new member moves the old one.
  object->setData("b", object->getMembers()[0].data);
  REQUIRE(object->getMembers().size() == 2);
  CHECK(object->getMembers()[1].data == util::toBytes("bytes"));
}
