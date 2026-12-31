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

// The NIB encoder (formats/resources/nib-encoder.h). Most archives are
// compared as text, with the objects by their numbers, since the order of the
// tables of classes and keys has no meaning. The expected texts follow from
// the class rules below and the rules of Apple's archives.

#include <string>

#include "common/formats/resources/nib-archive.h"
#include "common/formats/resources/nib-encoder.h"
#include "test-framework/test.h"

namespace {

using resources::ClassRules;
using resources::Graph;
using resources::NibArchive;
using resources::Object;

const char *const Rules[] = {
    "Button\t-\t-\tNSClassName:r NSOriginalClassName:r title:r",
    "Color\tOldColor,Value\t-\tname:r",
    "Item\t-\t-\ta:r b:r flag:b count:i size:f width:d blob:D weak:r~",
    "NSData\t-\t-\tNS.bytes:D",
    "NSLocalizableString\t-\tshared\tNS.bytes:D NSKey:r",
    "NSNumber\t-\tnumber\tNS.boolval:b NS.dblval:d NS.intval:i",
    "Sample\t-\tshared\tNS.dblval:d NS.intval:i",
    "NSString\t-\tshared\tNS.bytes:D",
    "Node\t-\tshared\tnext:r"};

ClassRules readRules() {
  ClassRules rules;
  std::string error;
  REQUIRE(rules.parse(Rules, sizeof(Rules) / sizeof(*Rules), error));
  return rules;
}

const ClassRules &getRules() {
  static const ClassRules Parsed = readRules();
  return Parsed;
}

util::Bytes encode(const Graph &graph, const Object &root,
                   resources::NibVariant variant = resources::NIB_APPKIT) {
  util::Bytes data;
  std::string error;
  REQUIRE(resources::encodeNib(graph, root, variant, data, error));
  return data;
}

std::string describe(const NibArchive::Value &value) {
  switch (value.type) {
  case NibArchive::INT8:
    return "i8:" + std::to_string(value.integer);
  case NibArchive::INT16:
    return "i16:" + std::to_string(value.integer);
  case NibArchive::INT32:
    return "i32:" + std::to_string(value.integer);
  case NibArchive::INT64:
    return "i64:" + std::to_string(value.integer);
  case NibArchive::BOOL_FALSE:
    return "false";
  case NibArchive::BOOL_TRUE:
    return "true";
  case NibArchive::FLOAT:
    return "f:" + std::to_string(value.number);
  case NibArchive::DOUBLE:
    return "d:" + std::to_string(value.number);
  case NibArchive::DATA:
    return "'" + util::toString(value.data) + "'";
  case NibArchive::NIL:
    return "nil";
  case NibArchive::OBJECT:
    return "@" + std::to_string(value.integer);
  }
  return "?";
}

// One line for each object: "number class: key=value ...".
std::string dump(const util::Bytes &data) {
  NibArchive archive;
  std::string error;
  REQUIRE(resources::parseNibArchive(data, archive, error));

  std::string text;
  for (size_t i = 0; i < archive.objects.size(); ++i) {
    const NibArchive::Object &object = archive.objects[i];
    text += std::to_string(i) + " " + archive.classes[object.classIndex].name +
            ":";
    for (const NibArchive::Value &value : object.values) {
      const std::string &key = archive.keys[value.key];
      text += " ";
      if (key == "UINibEncoderEmptyKey")
        text += "-";
      else
        text += key;
      text += "=" + describe(value);
    }
    text += "\n";
  }
  return text;
}

} // unnamed namespace

TEST("an archive is written byte for byte") {
  Graph graph(getRules());
  Object *item = graph.make("Item", "Item");
  item->setObject("weak", graph.text("NSString", "gone"));
  item->setInteger("count", 200);
  item->setBoolean("flag", true);
  item->setObject("b", nullptr);
  item->setObject("a", graph.text("NSString", "x"));

  // "NIBArchive", 1, 10, then count and offset of the objects, keys, values
  // and classes. The keys in the order of the rule: a, b, flag, count, weak
  // and NS.bytes of the string.
  const char *const expected =
      "4e494241726368697665 01000000 0a000000"
      "02000000 32000000 06000000 38000000"
      "06000000 55000000 02000000 69000000"
      // Item with 5 values from 0, NSString with 1 from 5
      "80 80 85   81 85 81"
      "81 61  81 62  84 666c6167  85 636f756e74  84 7765616b"
      "88 4e532e6279746573"
      "80 0a 01000000" // a: object 1
      "81 09"          // b: nil
      "82 05"          // flag: true
      "83 01 c800"     // count: 200 as int16
      "84 09"          // weak: nothing else reaches "gone"
      "85 08 81 78"    // NS.bytes: "x"
      "85 80 4974656d00"
      "89 80 4e53537472696e6700";

  std::string digits;
  for (const char *p = expected; *p; ++p)
    if (*p != ' ')
      digits += *p;
  CHECK_EQ(util::toHex(encode(graph, *item)), digits);
}

TEST("the integer types are the smallest signed ones, negative ones int64") {
  const struct {
    int64_t value;
    const char *expected;
  } cases[] = {{0, "i8:0"},
               {127, "i8:127"},
               {128, "i16:128"},
               {32767, "i16:32767"},
               {32768, "i32:32768"},
               {2147483647, "i32:2147483647"},
               {2147483648LL, "i64:2147483648"},
               {-1, "i64:-1"}};
  for (const auto &one : cases) {
    Graph graph(getRules());
    Object *item = graph.make("Item", "Item");
    item->setInteger("count", one.value);
    CHECK_EQ(dump(encode(graph, *item)),
             std::string("0 Item: count=") + one.expected + "\n");
  }
}

TEST("numbers are floats or doubles as the rule says") {
  Graph graph(getRules());
  Object *item = graph.make("Item", "Item");
  item->setNumber("width", 0.5);
  item->setNumber("size", 1.5);
  item->setBoolean("flag", false);
  item->setData("blob", util::toBytes("ab"));
  CHECK_EQ(dump(encode(graph, *item)),
           "0 Item: flag=false size=f:1.500000 width=d:0.500000 blob='ab'\n");
}

TEST("lists and dictionaries have an inlined form") {
  Graph graph(getRules());
  Object *array = graph.list("NSArray");
  Object *dictionary = graph.dictionary("NSMutableDictionary");
  Object *set = graph.list("NSMutableSet");
  Object *empty = graph.list("NSOrderedSet");
  dictionary->append(graph.text("NSString", "k"), graph.integer(2));
  set->append(graph.integer(2));
  array->append(dictionary);
  array->append(set);
  array->append(empty);

  CHECK_EQ(dump(encode(graph, *array)),
           "0 NSArray: NSInlinedValue=true -=@1 -=@4 -=@5\n"
           "1 NSMutableDictionary: NSInlinedValue=true -=@2 -=@3\n"
           "2 NSString: NS.bytes='k'\n"
           "3 NSNumber: NS.intval=i8:2\n"
           "4 NSMutableSet: NSInlinedValue=true -=@3\n"
           "5 NSOrderedSet: NSInlinedValue=true\n");
}

TEST("NSSet and NSOrderedSet of UIKit have numbered keys") {
  Graph graph(getRules());
  Object *array = graph.list("NSArray");
  Object *set = graph.list("NSSet");
  Object *ordered = graph.list("NSOrderedSet");
  Object *empty = graph.list("NSSet");
  Object *mutableSet = graph.list("NSMutableSet");
  Object *one = graph.text("NSString", "1");
  set->append(one);
  set->append(graph.text("NSString", "2"));
  ordered->append(one);
  mutableSet->append(one);
  array->append(set);
  array->append(ordered);
  array->append(empty);
  array->append(mutableSet);

  const util::Bytes data = encode(graph, *array, resources::NIB_UIKIT);
  CHECK_EQ(dump(data),
           "0 NSArray: NSInlinedValue=true -=@1 -=@4 -=@5 -=@6\n"
           "1 NSSet: NS.object.0=@2 NS.object.1=@3\n"
           "2 NSString: NS.bytes='1'\n"
           "3 NSString: NS.bytes='2'\n"
           "4 NSOrderedSet: NS.object.0=@2\n"
           "5 NSSet:\n"
           "6 NSMutableSet: NSInlinedValue=true -=@2\n");

  // The trailer of UIKit.
  CHECK_EQ(util::toString(util::Bytes(data.end() - 4, data.end())),
           std::string("LNE\0", 4));
}

TEST("integer(1) is not boolean(true), and equal numbers are one object") {
  Graph graph(getRules());
  Object *array = graph.list("NSArray");
  array->append(graph.integer(1));
  array->append(graph.boolean(true));
  array->append(graph.real(1));
  array->append(graph.integer(1));
  array->append(graph.boolean(true));
  array->append(graph.real(13));
  array->append(graph.integer(13));
  array->append(graph.real(0.5));
  array->append(graph.real(0.0));
  array->append(graph.real(-0.0));
  array->append(graph.integer(0));
  array->append(graph.integer(-13));
  array->append(graph.real(-13));

  // A number with the value of an earlier one is that one, also a double for
  // an integer.
  CHECK_EQ(dump(encode(graph, *array)),
           "0 NSArray: NSInlinedValue=true -=@1 -=@2 -=@1 -=@1 -=@2 -=@3 "
           "-=@3 -=@4 -=@5 -=@5 -=@5 -=@6 -=@6\n"
           "1 NSNumber: NS.intval=i8:1\n"
           "2 NSNumber: NS.boolval=true\n"
           "3 NSNumber: NS.dblval=d:13.000000\n"
           "4 NSNumber: NS.dblval=d:0.500000\n"
           "5 NSNumber: NS.dblval=d:0.000000\n"
           "6 NSNumber: NS.intval=i64:-13\n");
}

TEST("only the class rule of NSNumber compares numbers by their value") {
  Graph graph(getRules());
  Object *array = graph.list("NSArray");
  Object *one = graph.make("Sample", "Sample");
  one->setNumber("NS.dblval", 13);
  Object *two = graph.make("Sample", "Sample");
  two->setInteger("NS.intval", 13);
  array->append(one);
  array->append(two);
  CHECK_EQ(dump(encode(graph, *array)),
           "0 NSArray: NSInlinedValue=true -=@1 -=@2\n"
           "1 Sample: NS.dblval=d:13.000000\n"
           "2 Sample: NS.intval=i8:13\n");
}

TEST("equal objects with different pointers are one only for shared classes") {
  Graph graph(getRules());
  Object *array = graph.list("NSArray");
  for (int i = 0; i < 2; ++i) {
    // Equal from the leaves up: the key of the string is a string.
    Object *title = graph.text("NSLocalizableString", "Title");
    title->setObject("NSKey", graph.text("NSString", "key"));
    array->append(title);
    array->append(graph.data("NSData", util::toBytes("d")));
    array->append(graph.list("NSArray"));
  }
  // Another key, so another string.
  Object *other = graph.text("NSLocalizableString", "Title");
  other->setObject("NSKey", graph.text("NSString", "other"));
  array->append(other);
  array->append(graph.text("NSString", "Title"));

  CHECK_EQ(dump(encode(graph, *array)),
           "0 NSArray: NSInlinedValue=true -=@1 -=@3 -=@4 -=@1 -=@5 -=@6 "
           "-=@7 -=@9\n"
           "1 NSLocalizableString: NS.bytes='Title' NSKey=@2\n"
           "2 NSString: NS.bytes='key'\n"
           "3 NSData: NS.bytes='d'\n"
           "4 NSArray: NSInlinedValue=true\n"
           "5 NSData: NS.bytes='d'\n"
           "6 NSArray: NSInlinedValue=true\n"
           "7 NSLocalizableString: NS.bytes='Title' NSKey=@8\n"
           "8 NSString: NS.bytes='other'\n"
           "9 NSString: NS.bytes='Title'\n");
}

TEST("a class swapper has the keys of the class that it stands for") {
  Graph graph(getRules());
  Object *button = graph.make("NSClassSwapper", "Button");
  button->setObject("title", graph.text("NSString", "OK"));
  button->setObject("NSOriginalClassName", graph.text("NSString", "NSButton"));
  button->setObject("NSClassName", graph.text("NSString", "MyButton"));

  CHECK_EQ(dump(encode(graph, *button)),
           "0 NSClassSwapper: NSClassName=@1 NSOriginalClassName=@2 title=@3\n"
           "1 NSString: NS.bytes='MyButton'\n"
           "2 NSString: NS.bytes='NSButton'\n"
           "3 NSString: NS.bytes='OK'\n");
}

TEST("an object without values has 0 as its first value") {
  Graph graph(getRules());
  Object *item = graph.make("Item", "Item");
  item->setObject("a", graph.make("Item", "Item"));
  item->setInteger("count", 1);
  const util::Bytes data = encode(graph, *item);
  CHECK_EQ(dump(data), "0 Item: a=@1 count=i8:1\n1 Item:\n");
  // The second object: class 0, first value 0, no values.
  CHECK_EQ(util::toHex(data.data() + 53, 3), "808080");
}

TEST("objects are numbered depth first, and a cycle ends") {
  Graph graph(getRules());
  Object *root = graph.make("Item", "Item");
  Object *first = graph.make("Item", "Item");
  Object *second = graph.make("Item", "Item");
  Object *child = graph.make("Item", "Item");
  root->setObject("b", second);
  root->setObject("a", first);
  first->setObject("a", child);
  first->setObject("b", root);
  child->setObject("a", child);
  second->setObject("a", child);

  CHECK_EQ(dump(encode(graph, *root)), "0 Item: a=@1 b=@3\n"
                                       "1 Item: a=@2 b=@0\n"
                                       "2 Item: a=@2\n"
                                       "3 Item: a=@2\n");
}

TEST("a cycle of shared objects ends") {
  Graph graph(getRules());
  Object *first = graph.make("Node", "Node");
  Object *second = graph.make("Node", "Node");
  first->setObject("next", second);
  second->setObject("next", first);
  CHECK_EQ(dump(encode(graph, *first)), "0 Node: next=@1\n1 Node: next=@0\n");
}

TEST("a conditional reference does not archive its target") {
  Graph graph(getRules());
  Object *root = graph.make("Item", "Item");
  Object *view = graph.make("Item", "Item");
  Object *later = graph.make("Item", "Item");
  Object *missing = graph.make("Item", "Item");
  // 'view' refers to an object that is reached after it, and to one that
  // nothing else reaches.
  view->setObject("weak", later);
  view->setObject("a", graph.make("Item", "Item"));
  later->setObject("weak", missing);
  root->setObject("a", view);
  root->setObject("b", later);

  CHECK_EQ(dump(encode(graph, *root)), "0 Item: a=@1 b=@3\n"
                                       "1 Item: a=@2 weak=@3\n"
                                       "2 Item:\n"
                                       "3 Item: weak=nil\n");
}

TEST("a conditional reference finds the object that stands for its target") {
  Graph graph(getRules());
  Object *root = graph.make("Item", "Item");
  root->setObject("a", graph.text("NSString", "s"));
  root->setObject("weak", graph.text("NSString", "s"));
  CHECK_EQ(dump(encode(graph, *root)),
           "0 Item: a=@1 weak=@1\n1 NSString: NS.bytes='s'\n");
}

TEST("fallback classes follow the classes of the objects") {
  Graph graph(getRules());
  Object *color = graph.make("Color", "Color");
  NibArchive archive;
  std::string error;
  REQUIRE(resources::parseNibArchive(encode(graph, *color), archive, error));
  REQUIRE(archive.classes.size() == 3);
  CHECK_EQ(archive.classes[0].name, "Color");
  CHECK_EQ(archive.classes[1].name, "OldColor");
  CHECK_EQ(archive.classes[2].name, "Value");
  CHECK(archive.classes[0].fallbacks == (std::vector<uint32_t>{1, 2}));
}

TEST("long chains need no recursion") {
  Graph graph(getRules());
  Object *root = graph.make("Item", "Item");
  Object *last = root;
  Object *node = graph.make("Node", "Node");
  root->setObject("b", node);
  for (int i = 0; i < 100000; ++i) {
    Object *item = graph.make("Item", "Item");
    last->setObject("a", item);
    last = item;
    Object *next = graph.make("Node", "Node");
    node->setObject("next", next);
    node = next;
  }

  NibArchive archive;
  std::string error;
  REQUIRE(resources::parseNibArchive(encode(graph, *root), archive, error));
  REQUIRE(archive.objects.size() == 200002u);

  // The keys are sorted, so 'a' comes first: 0 is the root, then its chain of
  // items as 1 to 100000, then the chain of nodes.
  const auto isLink = [&](size_t from, size_t value, size_t to) {
    const auto &values = archive.objects[from].values;
    return value < values.size() &&
           values[value].type == NibArchive::OBJECT &&
           values[value].integer == static_cast<int64_t>(to);
  };
  REQUIRE(archive.objects[0].values.size() == 2);
  CHECK(isLink(0, 0, 1));
  CHECK(isLink(0, 1, 100001));
  size_t wrong = 0;
  for (size_t i = 1; i < 100000; ++i)
    wrong += !(archive.objects[i].values.size() == 1 && isLink(i, 0, i + 1));
  for (size_t i = 100001; i < 200001; ++i)
    wrong += !(archive.objects[i].values.size() == 1 && isLink(i, 0, i + 1));
  CHECK_EQ(wrong, 0u);
  CHECK(archive.objects[100000].values.empty());
  CHECK(archive.objects[200001].values.empty());
}

TEST("floats that are equal in the archive are shared") {
  // Item2 as a shared class with a float.
  const char *const classes[] = {"Size\t-\tshared\twidth:f"};
  resources::ClassRules rules;
  std::string error;
  REQUIRE(rules.parse(classes, 1, error));

  // The next float above 1 is 1 + 2^-23.
  const double values[] = {1.0, 1.0 + 1e-10, 1.0 + 1.0 / 8388608, 0.0, -0.0};
  const size_t expected[] = {0, 0, 1, 2, 3};
  Graph graph(rules);
  Object *array = graph.list("NSArray");
  for (const double value : values) {
    Object *size = graph.make("Size", "Size");
    size->setNumber("width", value);
    array->append(size);
  }

  util::Bytes data;
  REQUIRE(resources::encodeNib(graph, *array, resources::NIB_APPKIT, data,
                               error));
  NibArchive archive;
  REQUIRE(resources::parseNibArchive(data, archive, error));
  // The array and four sizes.
  REQUIRE(archive.objects.size() == 5);
  REQUIRE(archive.objects[0].values.size() == 6);
  for (size_t i = 0; i < 5; ++i)
    CHECK_EQ(archive.objects[0].values[i + 1].integer,
             static_cast<int64_t>(expected[i] + 1));
}
