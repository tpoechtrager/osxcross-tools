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

#include "common/base/plist/plist.h"
#include "common/formats/resources/nib-encoder.h"
#include "harness/compare.h"
#include "harness/nib-query.h"
#include "nib/class-rules.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

using resources::NibArchive;

namespace {

// An archive of UIKit, which is not rebuilt with class rules: a root with
// two objects, one of them with a list.
NibArchive makeArchive() {
  NibArchive archive;
  archive.classes = {{"NSObject", {}}, {"NSArray", {}}, {"UIView", {}}};
  archive.keys = {"a", "b", "UINibEncoderEmptyKey", "name", "x"};
  archive.trailer = {'L', 'N', 'E', 0};
  const auto value = [](uint32_t key, NibArchive::Type type, int64_t integer) {
    return NibArchive::Value{key, type, integer, 0, {}};
  };
  archive.objects = {
      {0, {value(0, NibArchive::OBJECT, 1), value(1, NibArchive::OBJECT, 2),
           value(4, NibArchive::DOUBLE, 0)}},
      {1, {value(2, NibArchive::OBJECT, 3), value(2, NibArchive::OBJECT, 4)}},
      {2, {value(3, NibArchive::INT8, 1)}},
      {2, {value(3, NibArchive::INT8, 2)}},
      {2, {value(3, NibArchive::DATA, 0)}},
  };
  archive.objects[4].values[0].data = util::toBytes("{{1, 2}, {3, 4}}");
  return archive;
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

} // unnamed namespace

TEST("each kind of difference in an archive") {
  const std::string reference = ut::tmpDir() + "/a.nib";
  const std::string ours = ut::tmpDir() + "/b.nib";
  write(reference, makeArchive());
  write(ours, makeArchive());
  CHECK(compare(reference, ours).same());

  typedef void (*Change)(NibArchive &);
  const struct {
    const char *name;
    Change change;
  } rows[] = {
      {"class", [](NibArchive &a) { a.classes[2].name = "UILabel"; }},
      {"fallback", [](NibArchive &a) { a.classes[2].fallbacks = {0}; }},
      {"key order",
       [](NibArchive &a) {
         std::swap(a.objects[0].values[0], a.objects[0].values[1]);
       }},
      {"name", [](NibArchive &a) { a.keys[3] = "other"; }},
      {"type",
       [](NibArchive &a) { a.objects[2].values[0].type = NibArchive::INT16; }},
      {"value", [](NibArchive &a) { a.objects[2].values[0].integer = 9; }},
      {"missing key", [](NibArchive &a) { a.objects[0].values.pop_back(); }},
      {"exchanged numbers",
       [](NibArchive &a) {
         std::swap(a.objects[2], a.objects[3]);
         std::swap(a.objects[1].values[0].integer,
                   a.objects[1].values[1].integer);
       }},
      {"shared object",
       [](NibArchive &a) { a.objects[1].values[1].integer = 3; }},
      {"trailer", [](NibArchive &a) { a.trailer.clear(); }},
      {"order of a list",
       [](NibArchive &a) {
         std::swap(a.objects[1].values[0].integer,
                   a.objects[1].values[1].integer);
       }},
      {"target",
       [](NibArchive &a) { a.objects[0].values[1].integer = 3; }},
      {"frame of zeros",
       [](NibArchive &a) {
         a.objects[4].values[0].data = util::toBytes("{{0, 0}, {0, 0}}");
       }},
      {"negative zero",
       [](NibArchive &a) { a.objects[0].values[2].number = -0.0; }},
  };
  for (const auto &row : rows) {
    ut::Context context(row.name);
    NibArchive archive = makeArchive();
    row.change(archive);
    write(ours, archive);
    CHECK(!compare(reference, ours).same());
  }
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
  resources::ClassRules rules;
  std::string error;
  REQUIRE(rules.parse(nib::AppKitClassRules, nib::AppKitClassRuleCount,
                      error));
  // A NIB with two actions of the root's IB.objectdata and one controller.
  const auto make = [&](const std::string &path, bool swapped,
                        const std::string &uuid) {
    resources::Graph graph(rules, 1000);
    resources::Object *data =
        graph.make("NSIBObjectData", "NSIBObjectData");
    resources::Object *connections = graph.list("NSMutableArray");
    for (int i = 0; i < 2; ++i) {
      resources::Object *action =
          graph.make("NSNibControlConnector", "NSNibControlConnector");
      action->setObject("NSLabel",
                        graph.text("NSString", i != swapped ? "a:" : "b:"));
      connections->append(action);
    }
    data->setObject("NSConnections", connections);
    resources::Object *controller =
        graph.make("IBNSWindowController", "IBNSWindowController");
    controller->setObject("uniqueIdentifierForStoryboardCompilation",
                          graph.text("NSString", uuid));
    data->setObject("NSRoot", controller);
    resources::Object *root = graph.make("NSObject", "NSObject");
    root->setObject("IB.objectdata", data);
    util::Bytes bytes;
    REQUIRE(resources::encodeNib(graph, *root, resources::NIB_APPKIT, bytes,
                                 error));
    REQUIRE(ut::writeFile(path, util::toString(bytes)));
  };

  const std::string a = ut::tmpDir() + "/a.storyboardc";
  const std::string b = ut::tmpDir() + "/b.storyboardc";
  make(a + "/x.nib", false, "11");
  make(b + "/x.nib", true, "22");
  harness::Comparison comparison = compare(a, b);
  CHECK(comparison.same());
  CHECK_EQ(comparison.tolerated["uuid"], 1u);

  make(b + "/x.nib", true, "11");
  comparison = compare(a, b);
  CHECK(comparison.same());
  CHECK_EQ(comparison.tolerated["order"], 1u);

  // In a XIB, the order of actions is that of Apple's tool.
  make(ut::tmpDir() + "/a.nib", false, "11");
  make(ut::tmpDir() + "/b.nib", true, "11");
  CHECK(!compare(ut::tmpDir() + "/a.nib", ut::tmpDir() + "/b.nib").same());

  // Info.plist names the UUID of each controller.
  for (const std::string &dir : {a, b}) {
    plist::Value uuids = plist::makeDict();
    uuids.set("one", plist::makeString(dir == a ? "11" : "33"));
    uuids.set("two", plist::makeString(dir == a ? "22" : "11"));
    plist::Value info = plist::makeDict();
    info.set("NSViewControllerIdentifiersToUUIDs", uuids);
    REQUIRE(ut::writeFile(dir + "/Info.plist", plist::writeBinary(info)));
  }
  make(a + "/x.nib", false, "11");
  make(b + "/x.nib", false, "11");
  CHECK(!compare(a, b).same());
}
