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

// nib-compare reports each kind of difference.

#include <cstring>
#include <sys/stat.h>

#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/formats/resources/nib-encoder.h"
#include "harness/compare.h"
#include "harness/nib-model.h"
#include "harness/nib-query.h"
#include "nib/class-rules.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

using resources::NibArchive;

namespace {

// What makeArchive() can do differently.
struct Variant {
  // The destination of an outlet collection.
  enum Collection { NONE, SUBVIEWS, OBJECT };

  Collection collection = NONE;
  bool reversedSubviews = false;
  bool otherOutlet = false;     // the destination of the outlet
  bool otherConstraint = false; // the item of the constraint
  bool swappedObject = false;   // two properties of an OBJECT destination
  bool otherColor = false;
  bool otherClass = false;     // of the class swapper
  bool otherEmbedded = false;  // the archive in the UINib
  // A second outlet and two collections of two members each, in the order that
  // these say.
  bool more = false;
  bool reversedOutlets = false;
  bool reversedMembers = false;
  bool reversedCollections = false;
};

util::Bytes encode(const resources::Graph &graph,
                   const resources::Object &root) {
  util::Bytes data;
  std::string error;
  REQUIRE(resources::encodeNib(graph, root, resources::NIB_UIKIT, data,
                               error));
  return data;
}

// An archive of UIKit with subviews, a color, an outlet, a class swapper and
// an embedded UINib, which its class rules rebuild. The subviews are among
// the objects at the top before their view, so that their numbers do not
// follow the order in it.
NibArchive makeArchive(const Variant &variant = Variant()) {
  resources::ClassRules rules;
  std::string error;
  REQUIRE(rules.parse(nib::UIKitClassRules, nib::UIKitClassRuleCount, error));

  resources::Graph inner(rules, 1000);
  resources::Object *innerView = inner.make("UIView", "UIView");
  innerView->setInteger("UIViewSemanticContentAttribute",
                        variant.otherEmbedded ? 8 : 7);
  resources::Object *innerRoot = inner.make("NSObject", "NSObject");
  innerRoot->setObject("UINibObjectsKey", innerView);
  const util::Bytes embedded = encode(inner, *innerRoot);

  resources::Graph graph(rules, 1000);
  resources::Object *view = graph.make("UIView", "UIView");
  view->setInteger("UIViewSemanticContentAttribute", 1);
  view->setData("UIBounds", util::toBytes("{{1, 2}, {3, 4}}"));
  resources::Object *subviews[2];
  for (int i = 0; i < 2; ++i) {
    subviews[i] = graph.make("UIView", "UIView");
    subviews[i]->setInteger("UIViewSemanticContentAttribute", i + 2);
    subviews[i]->setData("UIBounds", util::toBytes("{{5, 6}, {7, 8}}"));
  }
  resources::Object *list = graph.list("NSMutableArray");
  list->append(subviews[variant.reversedSubviews]);
  list->append(subviews[!variant.reversedSubviews]);
  view->setObject("UISubviews", list);
  resources::Object *color = graph.make("UIColor", "UIColor");
  color->setNumber("UIRed", variant.otherColor ? 0.5 : 0.25);
  view->setObject("UIBackgroundColor", color);

  resources::Object *controller =
      graph.make("UIClassSwapper", "UIViewController");
  controller->setObject(
      "UIClassName",
      graph.text("NSString", variant.otherClass ? "Other" : "Own"));
  controller->setObject("UIOriginalClassName",
                        graph.text("NSString", "UIViewController"));

  resources::Object *constraint =
      graph.make("NSLayoutConstraint", "NSLayoutConstraint");
  constraint->setObject("NSFirstItem", subviews[variant.otherConstraint]);
  constraint->setNumber("NSMultiplier", 0);
  resources::Object *outlet = graph.make("UIRuntimeOutletConnection",
                                         "UIRuntimeOutletConnection");
  outlet->setObject("UILabel", graph.text("NSString", "view"));
  outlet->setObject("UISource", controller);
  outlet->setObject("UIDestination",
                    variant.otherOutlet ? subviews[0] : view);

  resources::Object *cell = graph.make("UINib", "UINib");
  cell->setObject("archiveData", graph.data("NSData", embedded));

  resources::Object *top = graph.list("NSArray");
  top->append(subviews[0]);
  top->append(subviews[1]);
  top->append(view);
  top->append(controller);
  top->append(cell);
  resources::Object *connections = graph.list("NSArray");
  connections->append(outlet);
  if (variant.more) {
    resources::Object *second = graph.make("UIRuntimeOutletConnection",
                                           "UIRuntimeOutletConnection");
    second->setObject("UILabel", graph.text("NSString", "other"));
    second->setObject("UISource", controller);
    second->setObject("UIDestination", subviews[1]);
    connections = graph.list("NSArray");
    resources::Object *collections[2];
    const char *const labels[] = {"first", "second"};
    for (int i = 0; i < 2; ++i) {
      resources::Object *members = graph.list("NSMutableArray");
      members->append(subviews[variant.reversedMembers]);
      members->append(subviews[!variant.reversedMembers]);
      collections[i] = graph.make("UIRuntimeOutletCollectionConnection",
                                  "UIRuntimeOutletCollectionConnection");
      collections[i]->setObject("UILabel",
                                graph.text("NSString", labels[i]));
      collections[i]->setObject("UISource", controller);
      collections[i]->setObject("UIDestination", members);
    }
    for (int i = 0; i < 2; ++i)
      connections->append(
          collections[variant.reversedCollections ? !i : i]);
    connections->append(variant.reversedOutlets ? second : outlet);
    connections->append(variant.reversedOutlets ? outlet : second);
  }
  if (variant.collection != Variant::NONE) {
    resources::Object *destination = list;
    if (variant.collection == Variant::OBJECT) {
      destination = graph.make("UIRuntimeOutletConnection",
                               "UIRuntimeOutletConnection");
      destination->setObject("UISource", subviews[variant.swappedObject]);
      destination->setObject("UIDestination",
                             subviews[!variant.swappedObject]);
    }
    resources::Object *collection =
        graph.make("UIRuntimeOutletCollectionConnection",
                   "UIRuntimeOutletCollectionConnection");
    collection->setObject("UILabel", graph.text("NSString", "views"));
    collection->setObject("UISource", controller);
    collection->setObject("UIDestination", destination);
    connections->append(collection);
  }
  resources::Object *objects = graph.list("NSArray");
  objects->append(constraint);
  resources::Object *root = graph.make("NSObject", "NSObject");
  root->setObject("UINibTopLevelObjectsKey", top);
  root->setObject("UINibObjectsKey", objects);
  root->setObject("UINibConnectionsKey", connections);

  NibArchive archive;
  REQUIRE(resources::parseNibArchive(encode(graph, *root), archive, error));
  return archive;
}

// The object of this class, the second one if 'second'.
size_t find(const NibArchive &archive, const std::string &name,
            bool second = false) {
  for (size_t i = 0; i < archive.objects.size(); ++i)
    if (archive.classes[archive.objects[i].classIndex].name == name) {
      if (!second)
        return i;
      second = false;
    }
  FAIL("no such object");
  return 0;
}

// The value of 'key' in the object.
NibArchive::Value &get(NibArchive &archive, size_t object,
                       const std::string &key) {
  for (NibArchive::Value &value : archive.objects[object].values)
    if (archive.keys[value.key] == key)
      return value;
  FAIL("no such key");
  return archive.objects[object].values[0];
}

util::Bytes toBytes(const NibArchive &archive) {
  util::Bytes data;
  std::string error;
  REQUIRE(resources::writeNibArchive(archive, data, error));
  return data;
}

void write(const std::string &path, const NibArchive &archive) {
  util::Bytes data;
  std::string error;
  REQUIRE(resources::writeNibArchive(archive, data, error));
  REQUIRE(ut::writeFile(path, util::toString(data)));
}

harness::Comparison compare(const std::string &reference,
                            const std::string &ours) {
  harness::Comparison comparison;
  harness::compareProducts(reference, ours, comparison);
  return comparison;
}

const char *const Uuid = "4F1C2A9E-7B3D-4C5E-9A10-2B8D6E4F7A11";
const char *const OtherUuid = "9B2E7D14-0C6A-4F3B-8E21-5A7C9D1B3F60";
const char *const ThirdUuid = "C3A8F5B2-1D47-49E0-B6C9-7F2E4A8D0C15";

// What else makeAppKit() can do.
struct AppKit {
  bool swappedIds = false;       // the connections in the list of ids
  bool sharedConnections = false; // another property has their list
  bool sharedIds = false;
  bool uuidAsLabel = false; // the UUID is the label of a connection too
  // Both connections have this label and differ in their source.
  const char *label = nullptr;
};

// A NIB of AppKit with two connections of 'className' with the labels "a:"
// and "b:", in the other order if 'swapped', and a controller with the UUID.
void makeAppKit(const std::string &path, const char *className, bool swapped,
                const std::string &uuid, const AppKit &also = AppKit()) {
  resources::ClassRules rules;
  std::string error;
  REQUIRE(rules.parse(nib::AppKitClassRules, nib::AppKitClassRuleCount,
                      error));
  resources::Graph graph(rules, 1000);
  resources::Object *data = graph.make("NSIBObjectData", "NSIBObjectData");
  resources::Object *connections = graph.list("NSMutableArray");
  resources::Object *connectors[2];
  resources::Object *identifier = graph.text("NSString", uuid);
  for (int i = 0; i < 2; ++i) {
    connectors[i] = graph.make(className, className);
    resources::Object *own =
        graph.text("NSString", i != swapped ? "a:" : "b:");
    if (also.label)
      connectors[i]->setObject("NSSource", own);
    connectors[i]->setObject(
        "NSLabel", also.label ? graph.text("NSString", also.label)
                   : also.uuidAsLabel && i == 0 ? identifier
                                                : own);
    connections->append(connectors[i]);
  }
  if (also.sharedConnections)
    data->setObject("NSVisibleWindows", connections);
  data->setObject("NSConnections", connections);
  resources::Object *ids = graph.list("NSArray");
  ids->append(connectors[also.swappedIds]);
  ids->append(connectors[!also.swappedIds]);
  if (also.sharedIds)
    data->setObject("NSObjectsValues", ids);
  data->setObject("NSOidsKeys", ids);
  resources::Object *values = graph.list("NSArray");
  values->append(graph.integer(10));
  values->append(graph.integer(11));
  data->setObject("NSOidsValues", values);
  resources::Object *controller =
      graph.make("IBNSWindowController", "IBNSWindowController");
  controller->setObject("uniqueIdentifierForStoryboardCompilation",
                        identifier);
  data->setObject("NSRoot", controller);
  resources::Object *root = graph.make("NSObject", "NSObject");
  root->setObject("IB.objectdata", data);
  util::Bytes bytes;
  REQUIRE(resources::encodeNib(graph, *root, resources::NIB_APPKIT, bytes,
                               error));
  REQUIRE(ut::writeFile(path, util::toString(bytes)));
}

void writeInfo(const std::string &dir, const std::string &one,
               const std::string &two) {
  plist::Value uuids = plist::makeDict();
  uuids.set("one", plist::makeString(one));
  uuids.set("two", plist::makeString(two));
  plist::Value info = plist::makeDict();
  info.set("NSViewControllerIdentifiersToUUIDs", uuids);
  REQUIRE(ut::writeFile(dir + "/Info.plist", plist::writeBinary(info)));
}

// An archive of AppKit with an NSNib that has 'inner' as its data.
util::Bytes embed(const util::Bytes &inner) {
  resources::ClassRules rules;
  std::string error;
  REQUIRE(rules.parse(nib::AppKitClassRules, nib::AppKitClassRuleCount,
                      error));
  resources::Graph graph(rules, 1000);
  resources::Object *nib = graph.make("NSNib", "NSNib");
  nib->setObject("NSNibFileData", graph.data("NSData", inner));
  resources::Object *root = graph.make("NSObject", "NSObject");
  root->setObject("IB.objectdata", nib);
  util::Bytes data;
  REQUIRE(resources::encodeNib(graph, *root, resources::NIB_APPKIT, data,
                               error));
  return data;
}

} // unnamed namespace

namespace {

typedef void (*Change)(NibArchive &);

// The same graph with other numbers: two views change places.
void exchangeViews(NibArchive &a) {
  const size_t one = find(a, "UIView"),
               two = find(a, "UIView", /*second=*/true);
  std::swap(a.objects[one], a.objects[two]);
  for (NibArchive::Object &object : a.objects)
    for (NibArchive::Value &value : object.values)
      if (value.type == NibArchive::OBJECT) {
        if (value.integer == static_cast<int64_t>(one))
          value.integer = two;
        else if (value.integer == static_cast<int64_t>(two))
          value.integer = one;
      }
}

// Changes after which the class rules do not give the archive any more.
const struct {
  const char *name;
  Change change;
} Forms[] = {
    {"class",
     [](NibArchive &a) {
       a.classes[a.objects[find(a, "UIView")].classIndex].name = "UIFont";
     }},
    {"fallback",
     [](NibArchive &a) {
       a.classes[a.objects[find(a, "UIView")].classIndex].fallbacks = {0};
     }},
    {"key order",
     [](NibArchive &a) {
       std::swap(a.objects[0].values[0], a.objects[0].values[1]);
     }},
    {"name", [](NibArchive &a) { a.keys[0] = "other"; }},
    {"type",
     [](NibArchive &a) {
       get(a, find(a, "UIView"), "UIViewSemanticContentAttribute").type =
           NibArchive::INT16;
     }},
    {"missing key", [](NibArchive &a) { a.objects[0].values.pop_back(); }},
    {"exchanged numbers", exchangeViews},
    {"trailer", [](NibArchive &a) { a.trailer.clear(); }},
};

// Changes of values that leave an archive as the encoder writes it.
const struct {
  const char *name;
  Change change;
  const char *changed;
} Values[] = {
    {"value",
     [](NibArchive &a) {
       get(a, find(a, "UIView"), "UIViewSemanticContentAttribute").integer =
           9;
     },
     "UIViewSemanticContentAttribute"},
    {"frame of zeros",
     [](NibArchive &a) {
       get(a, find(a, "UIView"), "UIBounds").data =
           util::toBytes("{{0, 0}, {0, 0}}");
     },
     "UIBounds"},
    {"negative zero",
     [](NibArchive &a) {
       get(a, find(a, "NSLayoutConstraint"), "NSMultiplier").number = -0.0;
     },
     "NSMultiplier"},
};

bool isRebuilt(const NibArchive &archive) {
  harness::Tree tree;
  std::string error;
  return harness::loadTree(toBytes(archive), tree, error) &&
         harness::canRebuild(tree, "", error);
}

// Compares two archives that both can be rebuilt: the comparison itself has
// to find the difference, and name 'changed'.
void checkDiffers(const NibArchive &reference, const NibArchive &ours,
                  const std::string &changed) {
  const std::string a = ut::tmpDir() + "/a.nib", b = ut::tmpDir() + "/b.nib";
  write(a, reference);
  write(b, ours);
  CHECK(isRebuilt(reference));
  CHECK(isRebuilt(ours));
  const harness::Comparison comparison = compare(a, b);
  REQUIRE(!comparison.same());
  CHECK_NOT_CONTAINS(comparison.differences[0], "cannot be rebuilt");
  CHECK_CONTAINS(comparison.differences[0], changed);
}

} // unnamed namespace

TEST("two archives that can be rebuilt differ") {
  const struct {
    const char *name;
    bool Variant::*change;
    const char *changed;
  } variants[] = {
      {"order of subviews", &Variant::reversedSubviews, "UISubviews"},
      {"target of an outlet", &Variant::otherOutlet, "UIDestination"},
      {"item of a constraint", &Variant::otherConstraint, "NSFirstItem"},
      {"color", &Variant::otherColor, "UIRed"},
      {"class of a swapper", &Variant::otherClass, "UIClassName"},
      {"embedded archive", &Variant::otherEmbedded, "NS.bytes/"},
  };
  for (const auto &row : variants) {
    ut::Context context(row.name);
    Variant variant;
    variant.*row.change = true;
    checkDiffers(makeArchive(), makeArchive(variant), row.changed);
  }
  for (const auto &row : Values) {
    ut::Context context(row.name);
    NibArchive archive = makeArchive();
    row.change(archive);
    checkDiffers(makeArchive(), archive, row.changed);
  }
}

TEST("a list that another property has keeps its order") {
  // The destinations of an outlet collection are in any order, unless their
  // list is that of the subviews too.
  Variant shared;
  shared.collection = Variant::SUBVIEWS;
  Variant reversed = shared;
  reversed.reversedSubviews = true;
  checkDiffers(makeArchive(shared), makeArchive(reversed), "UISubviews");

  // A destination that is no list has no order at all.
  Variant object;
  object.collection = Variant::OBJECT;
  Variant swapped = object;
  swapped.swappedObject = true;
  checkDiffers(makeArchive(object), makeArchive(swapped), "UISource");

  const std::string a = ut::tmpDir() + "/a.storyboardc/x.nib",
                    b = ut::tmpDir() + "/b.storyboardc/x.nib";
  AppKit connections, ids;
  connections.sharedConnections = true;
  ids.sharedIds = true;
  for (const AppKit &also : {connections, ids}) {
    ut::Context context(also.sharedIds ? "ids" : "connections");
    makeAppKit(a, "NSNibControlConnector", false, Uuid, also);
    makeAppKit(b, "NSNibControlConnector", true, Uuid, also);
    CHECK(!compare(a, b).same());
  }
}

TEST("the tables of classes and keys are compared") {
  const std::string a = ut::tmpDir() + "/a.nib", b = ut::tmpDir() + "/b.nib";
  write(b, makeArchive());
  const struct {
    const char *name;
    Change change;
  } rows[] = {
      {"unused key", [](NibArchive &a) { a.keys.push_back("UnusedKey"); }},
      {"unused class",
       [](NibArchive &a) { a.classes.push_back({"UnusedClass", {}}); }},
      {"fallback of a fallback",
       [](NibArchive &a) {
         for (NibArchive::Class &entry : a.classes)
           if (entry.name == "NSColor")
             entry.fallbacks = {0};
       }},
      {"key twice", [](NibArchive &a) { a.keys.push_back(a.keys[0]); }},
      {"class twice",
       [](NibArchive &a) { a.classes.push_back(a.classes[0]); }},
  };
  for (const auto &row : rows) {
    ut::Context context(row.name);
    NibArchive archive = makeArchive();
    row.change(archive);
    write(a, archive);
    const harness::Comparison comparison = compare(a, b);
    REQUIRE(!comparison.same());
    CHECK_CONTAINS(comparison.differences[0], "table");
  }
  // Twice on both sides is no archive that the comparison understands, too.
  NibArchive twice = makeArchive();
  twice.keys.push_back(twice.keys[0]);
  write(a, twice);
  CHECK(!compare(a, a).same());
}

TEST("a cycle through empty keys ends") {
  NibArchive cycle;
  cycle.classes = {{"NSObject", {}}};
  cycle.keys = {""};
  cycle.trailer = {'L', 'N', 'E', 0};
  cycle.objects = {{0, {{0, NibArchive::OBJECT, 1, 0, {}}}},
                   {0, {{0, NibArchive::OBJECT, 1, 0, {}}}}};
  const std::string a = ut::tmpDir() + "/a.nib", b = ut::tmpDir() + "/b.nib";
  write(a, cycle);
  write(b, makeArchive());
  CHECK(!compare(a, b).same());
}

TEST("a folder that cannot be listed is a difference") {
  const std::string a = ut::tmpDir() + "/a", b = ut::tmpDir() + "/b";
  REQUIRE(ut::writeFile(a + "/x", "x"));
  REQUIRE(ut::writeFile(b + "/x", "x"));
  for (const std::string &side : {a, b}) {
    ut::Context context(side);
    REQUIRE(::chmod(side.c_str(), 0300) == 0);
    std::vector<std::string> names;
    const bool listed = util::listDirectory(side, names);
    const harness::Comparison comparison = compare(a, b);
    REQUIRE(::chmod(side.c_str(), 0700) == 0);
    if (listed)
      SKIP("every folder can be listed here");
    REQUIRE(!comparison.same());
    CHECK_CONTAINS(comparison.differences[0], "cannot list " + side);
  }
}

TEST("an archive that cannot be rebuilt is a difference of its own") {
  const std::string a = ut::tmpDir() + "/a.nib", b = ut::tmpDir() + "/b.nib";
  write(a, makeArchive());
  write(b, makeArchive());
  CHECK(compare(a, b).same());
  for (const auto &row : Forms) {
    ut::Context context(row.name);
    NibArchive archive = makeArchive();
    row.change(archive);
    write(b, archive);
    const harness::Comparison comparison = compare(a, b);
    REQUIRE(!comparison.same());
    CHECK_CONTAINS(comparison.differences[0], "cannot be rebuilt");
  }
}

TEST("a reference of another form differs from a rebuilt archive") {
  const std::string a = ut::tmpDir() + "/a.nib", b = ut::tmpDir() + "/b.nib";
  write(b, makeArchive());
  for (const auto &row : Forms) {
    ut::Context context(row.name);
    NibArchive archive = makeArchive();
    row.change(archive);
    write(a, archive);
    const harness::Comparison comparison = compare(a, b);
    REQUIRE(!comparison.same());
    CHECK_NOT_CONTAINS(comparison.differences[0], "cannot be rebuilt");
  }
}

TEST("a class swapper without its original class is a difference") {
  const std::string a = ut::tmpDir() + "/a.nib", b = ut::tmpDir() + "/b.nib";
  struct Platform {
    const char *swapper, *key;
    NibArchive original;
  };
  resources::ClassRules rules;
  std::string error;
  REQUIRE(rules.parse(nib::AppKitClassRules, nib::AppKitClassRuleCount,
                      error));
  resources::Graph graph(rules, 1000);
  resources::Object *swapper = graph.make("NSClassSwapper", "NSObject");
  swapper->setObject("NSClassName", graph.text("NSString", "Own"));
  swapper->setObject("NSOriginalClassName",
                     graph.text("NSString", "NSObject"));
  resources::Object *root = graph.make("NSObject", "NSObject");
  root->setObject("IB.objectdata", swapper);
  util::Bytes data;
  REQUIRE(resources::encodeNib(graph, *root, resources::NIB_APPKIT, data,
                               error));
  NibArchive appKit;
  REQUIRE(resources::parseNibArchive(data, appKit, error));

  const Platform platforms[] = {
      {"NSClassSwapper", "NSOriginalClassName", appKit},
      {"UIClassSwapper", "UIOriginalClassName", makeArchive()},
  };
  for (const Platform &platform : platforms) {
    const size_t object = find(platform.original, platform.swapper);
    for (int kind = 0; kind < 4; ++kind) {
      ut::Context context(std::string(platform.swapper) + " " +
                          std::to_string(kind));
      NibArchive archive = platform.original;
      NibArchive::Value &value = get(archive, object, platform.key);
      if (kind == 0) { // missing
        std::vector<NibArchive::Value> &values =
            archive.objects[object].values;
        values.erase(values.begin() + (&value - values.data()));
      } else if (kind == 1) { // nil
        value.type = NibArchive::NIL;
      } else if (kind == 2) { // of another type
        value.type = NibArchive::INT8;
        value.integer = 1;
      } else { // of another class
        value.integer = 0;
      }
      write(a, platform.original);
      write(b, archive);
      const harness::Comparison comparison = compare(a, b);
      REQUIRE(!comparison.same());
      CHECK_CONTAINS(comparison.differences[0], "original class");
    }
  }
}

TEST("only a storyboard may have its connections in another order") {
  // A XIB below a folder that only looks like a storyboard.
  const std::string dir = ut::tmpDir() + "/old.storyboardc-results";
  makeAppKit(dir + "/a.nib", "NSNibControlConnector", false, "1");
  makeAppKit(dir + "/b.nib", "NSNibControlConnector", true, "1");
  CHECK(!compare(dir + "/a.nib", dir + "/b.nib").same());
}

TEST("a storyboard of UIKit has only its collections in any order") {
  Variant usual;
  usual.more = true;
  const auto check = [&](const Variant &variant, const std::string &name,
                         bool same) {
    ut::Context context(name);
    const std::string a = ut::tmpDir() + "/a" + name,
                      b = ut::tmpDir() + "/b" + name;
    write(a + "/x.nib", makeArchive(usual));
    write(b + "/x.nib", makeArchive(variant));
    CHECK_EQ(compare(a, b).same(), same);
  };
  Variant outlets = usual, members = usual, collections = usual;
  outlets.reversedOutlets = true;
  members.reversedMembers = true;
  collections.reversedCollections = true;
  check(outlets, ".storyboardc", false);
  check(members, ".storyboardc", false);
  check(collections, ".storyboardc", true);
  // A XIB has the members in any order, too.
  check(members, "", true);
  check(outlets, "", false);
}

TEST("the text of a reference needs an archive with its numbers") {
  const std::string path = ut::tmpDir() + "/a.nib";
  std::string text;
  write(path, makeArchive());
  CHECK(harness::writeProductsText(path, text, /*reference=*/true));
  NibArchive archive = makeArchive();
  exchangeViews(archive);
  write(path, archive);
  CHECK(!harness::writeProductsText(path, text, /*reference=*/true));
}

TEST("files of a tree") {
  const std::string a = ut::tmpDir() + "/a", b = ut::tmpDir() + "/b";
  for (const std::string &dir : {a, b}) {
    REQUIRE(ut::writeFile(dir + "/x.strings", "x"));
    plist::Value list = plist::makeDict();
    list.set("de", plist::makeString(dir + "/de.strings"));
    REQUIRE(ut::writeFile(dir + "/StringsFiles.plist",
                          plist::writeBinary(list)));
    REQUIRE(ut::writeFile(dir + "/Info.plist",
                          plist::writeBinary(plist::makeDict())));
  }
  // Paths of strings files count by their name.
  CHECK(compare(a, b).same());

  REQUIRE(ut::writeFile(b + "/more", "x"));
  CHECK_CONTAINS(compare(a, b).differences.at(0), "additional");
  ut::removeAll(b + "/more");

  plist::Value info = plist::makeDict();
  info.set("NSStoryboardVersion", plist::makeInteger(1));
  REQUIRE(ut::writeFile(b + "/Info.plist", plist::writeBinary(info)));
  CHECK(!compare(a, b).same());

  ut::removeAll(b + "/Info.plist");
  CHECK_CONTAINS(compare(a, b).differences.at(0), "missing");
}

TEST("the order of connections and UUIDs of storyboards") {
  const auto make = [](const std::string &path, bool swapped,
                       const std::string &uuid) {
    makeAppKit(path, "NSNibControlConnector", swapped, uuid);
  };

  const std::string a = ut::tmpDir() + "/a.storyboardc";
  const std::string b = ut::tmpDir() + "/b.storyboardc";
  make(a + "/x.nib", false, Uuid);
  make(b + "/x.nib", true, OtherUuid);
  harness::Comparison comparison = compare(a, b);
  CHECK(comparison.same());
  CHECK_EQ(comparison.tolerated["uuid"], 1u);

  make(b + "/x.nib", true, Uuid);
  comparison = compare(a, b);
  CHECK(comparison.same());
  CHECK_EQ(comparison.tolerated["order"], 1u);

  // In a XIB, the order of actions is that of Apple's tool.
  make(ut::tmpDir() + "/a.nib", false, Uuid);
  make(ut::tmpDir() + "/b.nib", true, Uuid);
  CHECK(!compare(ut::tmpDir() + "/a.nib", ut::tmpDir() + "/b.nib").same());

  // Info.plist names the UUID of each controller.
  writeInfo(a, Uuid, OtherUuid);
  writeInfo(b, ThirdUuid, Uuid);
  make(a + "/x.nib", false, Uuid);
  make(b + "/x.nib", false, Uuid);
  CHECK(!compare(a, b).same());
  // Also if the order of the connections is all that differs in the NIB.
  make(b + "/x.nib", true, Uuid);
  CHECK(!compare(a, b).same());
}

TEST("only a UUID that nothing else refers to stands for another one") {
  const std::string a = ut::tmpDir() + "/a.storyboardc",
                    b = ut::tmpDir() + "/b.storyboardc";
  // The string is the label of a connection too.
  AppKit label;
  label.uuidAsLabel = true;
  makeAppKit(a + "/x.nib", "NSNibControlConnector", false, Uuid, label);
  makeAppKit(b + "/x.nib", "NSNibControlConnector", false, OtherUuid, label);
  CHECK(!compare(a, b).same());

  for (const char *text : {"", "11", "4F1C2A9E-7B3D-4C5E-9A10-2B8D6E4F7A1G"}) {
    ut::Context context(text);
    makeAppKit(a + "/x.nib", "NSNibControlConnector", false, text);
    makeAppKit(b + "/x.nib", "NSNibControlConnector", false, Uuid);
    CHECK(!compare(a, b).same());
    makeAppKit(a + "/x.nib", "NSNibControlConnector", false, Uuid);
    writeInfo(a, text, Uuid);
    writeInfo(b, OtherUuid, ThirdUuid);
    CHECK(!compare(a, b).same());
    ut::removeAll(a + "/Info.plist");
    ut::removeAll(b + "/Info.plist");
  }
}

TEST("the list of ids follows only a permitted permutation") {
  const std::string a = ut::tmpDir() + "/a.nib", b = ut::tmpDir() + "/b.nib";
  makeAppKit(a, "NSNibOutletConnector", false, "1");
  // Another order of the ids than of the outlets, which a XIB keeps.
  AppKit otherIds;
  otherIds.swappedIds = true;
  makeAppKit(b, "NSNibOutletConnector", false, "1", otherIds);
  CHECK(!compare(a, b).same());
  // Plain connectors of one label may change their order.
  AppKit early;
  early.label = "priority of 999990.";
  makeAppKit(a, "NSNibConnector", false, "1", early);
  makeAppKit(b, "NSNibConnector", true, "1", early);
  CHECK(compare(a, b).same());
  early.swappedIds = true;
  makeAppKit(b, "NSNibConnector", true, "1", early);
  CHECK(!compare(a, b).same());
  // Those of other labels may not: the label has the priority.
  makeAppKit(a, "NSNibConnector", false, "1");
  makeAppKit(b, "NSNibConnector", true, "1");
  CHECK(!compare(a, b).same());
}

TEST("text that starts like an archive is only text") {
  NibArchive archive = makeArchive();
  get(archive, find(archive, "UIView"), "UIBounds").data =
      util::toBytes("NIBArchive");
  const std::string a = ut::tmpDir() + "/a.nib", b = ut::tmpDir() + "/b.nib";
  write(a, archive);
  write(b, archive);
  CHECK(compare(a, b).same());
  get(archive, find(archive, "UIView"), "UIBounds").data =
      util::toBytes("NIBArchive?");
  write(b, archive);
  CHECK_CONTAINS(compare(a, b).differences.at(0), "NIBArchive?");
}

TEST("embedded archives have to be archives, at most 8 deep") {
  const std::string a = ut::tmpDir() + "/a.nib";
  REQUIRE(ut::writeFile(
      a, util::toString(embed(util::toBytes("NIBArchive and no more")))));
  CHECK(!compare(a, a).same());

  util::Bytes data = toBytes(makeArchive());
  // makeArchive() already has one archive in another.
  for (int depth = 1; depth <= 8; ++depth) {
    data = embed(data);
    REQUIRE(ut::writeFile(a, util::toString(data)));
    CHECK_EQ(compare(a, a).same(), depth <= 7);
  }
}

TEST("long chains and shared objects take one walk") {
  const int length = 100000;
  NibArchive archive;
  archive.classes = {{"NSObject", {}}, {"NSArray", {}}, {"NSNumber", {}}};
  archive.keys = {"UINibObjectsKey", "NSInlinedValue",
                  "UINibEncoderEmptyKey", "NS.intval"};
  archive.trailer = {'L', 'N', 'E', 0};
  archive.objects = {{0, {{0, NibArchive::OBJECT, 1, 0, {}}}}};
  // Each list has the next object twice.
  for (int i = 1; i < length; ++i) {
    const NibArchive::Value next = {2, NibArchive::OBJECT, i + 1, 0, {}};
    archive.objects.push_back(
        {1, {{1, NibArchive::BOOL_TRUE, 0, 0, {}}, next, next}});
  }
  archive.objects.push_back({2, {{3, NibArchive::INT8, 1, 0, {}}}});
  const std::string a = ut::tmpDir() + "/a.nib", b = ut::tmpDir() + "/b.nib";
  write(a, archive);
  CHECK(compare(a, a).same());
  archive.objects.back().values[0].integer = 2;
  write(b, archive);
  CHECK(!compare(a, b).same());
}

TEST("property lists are compared as typed values") {
  const std::string a = ut::tmpDir() + "/a.plist",
                    b = ut::tmpDir() + "/b.plist";
  plist::Value one = plist::makeDict(), other = plist::makeDict();
  one.set("a", plist::makeString("x"));
  one.set("b", plist::makeString("y"));
  other.set("a", plist::makeString("x;b=1:y"));
  REQUIRE(ut::writeFile(a, plist::writeBinary(one)));
  REQUIRE(ut::writeFile(b, plist::writeBinary(other)));
  CHECK(!compare(a, b).same());
  other = plist::makeDict();
  other.set("b", plist::makeString("y"));
  other.set("a", plist::makeString("x"));
  REQUIRE(ut::writeFile(b, plist::writeXML(other)));
  CHECK(compare(a, b).same());
}

TEST("a list of pairs that cannot be used is refused") {
  const std::string path = ut::tmpDir() + "/list";
  std::vector<std::pair<std::string, std::string>> rows;
  std::string error;
  CHECK(!harness::readList(path, rows, error));
  for (const char *text : {"", "a\n", "a\t\n", "\tb\n", "a\tb\tc\n",
                           "a\tb\n\n"}) {
    ut::Context context(text);
    REQUIRE(ut::writeFile(path, text));
    rows.clear();
    CHECK(!harness::readList(path, rows, error));
  }
  CHECK_CONTAINS(error, ":2:");
  REQUIRE(ut::writeFile(path, "a\tb\n"));
  rows.clear();
  REQUIRE(harness::readList(path, rows, error));
  CHECK_EQ(rows.size(), 1u);
}

namespace {

// A NIB with a gray color space, with a profile of these bytes or none ("").
void makeColorSpace(const std::string &path, const std::string &profile,
                    int64_t model) {
  resources::ClassRules rules;
  std::string error;
  REQUIRE(rules.parse(nib::AppKitClassRules, nib::AppKitClassRuleCount,
                      error));
  resources::Graph graph(rules, 100);
  resources::Object *space = graph.make("NSColorSpace", "NSColorSpace");
  space->setInteger("NSID", 9);
  space->setInteger("NSModel", model);
  if (!profile.empty())
    space->setObject("NSICC",
                     graph.data("NSData", util::Bytes(profile.begin(),
                                                      profile.end())));
  resources::Object *root = graph.make("NSObject", "NSObject");
  root->setObject("IB.objectdata", space);
  util::Bytes bytes;
  REQUIRE(resources::encodeNib(graph, *root, resources::NIB_APPKIT, bytes,
                               error));
  REQUIRE(ut::writeFile(path, util::toString(bytes)));
}

} // unnamed namespace

TEST("a color space of ours may lack the profile of the reference") {
  const std::string a = ut::tmpDir() + "/a.nib", b = ut::tmpDir() + "/b.nib";
  makeColorSpace(a, "profile", 0);
  makeColorSpace(b, "", 0);
  harness::Comparison comparison = compare(a, b);
  CHECK(comparison.same());
  CHECK(comparison.tolerated["icc"] == 1);

  // Not the other way round, and not with another profile of ours.
  CHECK(!compare(b, a).same());
  makeColorSpace(b, "another", 0);
  CHECK(!compare(a, b).same());

  // Everything else still counts.
  makeColorSpace(b, "", 1);
  CHECK(!compare(a, b).same());

  // The text of a reference leaves the profile out; ours must not have one.
  std::string text, without;
  REQUIRE(harness::writeProductsText(a, text, /*reference=*/true));
  makeColorSpace(b, "", 0);
  REQUIRE(harness::writeProductsText(b, without, /*reference=*/false));
  CHECK(text.substr(text.find('\n')) == without.substr(without.find('\n')));
  CHECK(!harness::writeProductsText(a, text, /*reference=*/false));
}

// Only Apple's form of a profile goes: everything else stays and counts.
TEST("what is not a color profile stays") {
  const std::string a = ut::tmpDir() + "/a.nib", b = ut::tmpDir() + "/b.nib";
  makeColorSpace(b, "", 0);
  const auto differs = [&](const resources::NibArchive &archive) {
    util::Bytes bytes;
    std::string error;
    REQUIRE(resources::writeNibArchive(archive, bytes, error));
    REQUIRE(ut::writeFile(a, util::toString(bytes)));
    return !compare(a, b).same();
  };
  makeColorSpace(a, "profile", 0);
  std::string written;
  REQUIRE(ut::readFile(a, written));
  resources::NibArchive good;
  std::string error;
  REQUIRE(resources::parseNibArchive(util::toBytes(written), good, error));
  CHECK(!differs(good));

  // Indices of the color space, the data object and the key "NSICC".
  size_t space = 0, data = 0, key = 0;
  for (size_t i = 0; i < good.objects.size(); ++i) {
    const std::string &name = good.classes[good.objects[i].classIndex].name;
    if (name == "NSColorSpace")
      space = i;
    if (name == "NSData")
      data = i;
  }
  for (size_t i = 0; i < good.keys.size(); ++i)
    if (good.keys[i] == "NSICC")
      key = i;
  REQUIRE(space);
  REQUIRE(data);

  resources::NibArchive archive = good;
  archive.classes[archive.objects[data].classIndex].name = "NSString";
  {
    ut::Context context("a string as the profile");
    CHECK(differs(archive));
  }

  archive = good;
  for (resources::NibArchive::Value &value : archive.objects[space].values)
    if (value.key == key)
      value.integer = static_cast<int64_t>(space);
  {
    ut::Context context("a color space that is its own profile");
    CHECK(differs(archive));
  }

  archive = good;
  resources::NibArchive::Value other = archive.objects[0].values[0];
  other.integer = static_cast<int64_t>(data);
  archive.objects[0].values.push_back(other);
  {
    ut::Context context("a profile that something else uses");
    CHECK(differs(archive));
  }

  archive = good;
  archive.keys.push_back("NSUnused");
  {
    ut::Context context("an unused entry of a table");
    CHECK(differs(archive));
  }

  // Changed components differ with or without a profile.
  archive = good;
  for (resources::NibArchive::Value &value : archive.objects[space].values)
    if (value.key != key) {
      value.integer += 1;
      break;
    }
  {
    ut::Context context("another value of the color space");
    CHECK(differs(archive));
  }

  // A profile of ours is compared as everything else.
  CHECK(!compare(b, a).same());
}
