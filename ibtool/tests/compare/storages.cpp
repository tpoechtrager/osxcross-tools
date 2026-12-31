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

// The tolerance of repeated trait storages: what it takes, and what stays a
// difference.

#include <functional>
#include <string>
#include <vector>

#include "common/base/util/file.h"
#include "common/formats/resources/nib-archive.h"
#include "common/formats/resources/nib-encoder.h"
#include "harness/compare.h"
#include "nib/class-rules.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// A storage of the "spacing" of one of two views that look the same, with a
// record of this value.
struct Storage {
  int view;
  double value;
};

typedef std::vector<Storage> Storages;

resources::Object *makeStorage(resources::Graph &graph,
                               resources::Object *view, double value,
                               resources::Object *other = nullptr) {
  resources::Object *storage = graph.make("_UIAttributeTraitStorage",
                                          "_UIAttributeTraitStorage");
  storage->setObject("UIObject", view);
  storage->setObject("UIKeyPath", graph.text("NSString", "spacing"));
  resources::Object *record = graph.make("_UIAttributeTraitStorageRecord",
                                         "_UIAttributeTraitStorageRecord");
  resources::Object *traits =
      graph.make("UITraitCollection", "UITraitCollection");
  traits->setInteger(
      "UITraitCollectionBuiltinTrait-_UITraitNameVerticalSizeClass", 1);
  record->setObject("UITraitCollection", traits);
  resources::Object *number = graph.make("NSNumber", "NSNumber");
  number->setNumber("NS.dblval", value);
  record->setObject("UIValue", other ? other : number);
  resources::Object *records = graph.list("NSMutableArray");
  records->append(record);
  storage->setObject("UIRecords", records);
  return storage;
}

// A relationship storage of the first view, about both views in this order.
resources::Object *makeMask(resources::Graph &graph,
                            resources::Object *const (&views)[2],
                            const std::vector<int> &candidates) {
  resources::Object *storage = graph.make("_UIRelationshipTraitStorage",
                                          "_UIRelationshipTraitStorage");
  storage->setObject("UIObject", views[0]);
  storage->setObject("UIKeyPath",
                     graph.text("NSString", "traitStorageSubviews"));
  storage->setObject("UIRecords", graph.list("NSMutableArray"));
  resources::Object *set = graph.list("NSOrderedSet");
  for (const int view : candidates)
    set->append(views[view]);
  storage->setObject("UIRelationshipCandidates", set);
  return storage;
}

// What a NIB of the tests has: the items of the storages of each list, as
// attribute storages, and in the first list the masks with these candidates.
struct Nib {
  std::vector<Storages> lists;
  std::vector<std::vector<int>> masks;
  // Arrays in arrays, this deep and each holding the next one twice, as the
  // value of every record.
  int depth = 0;
};

void makeNib(const std::string &path, const Nib &nib) {
  resources::ClassRules rules;
  std::string error;
  REQUIRE(rules.parse(nib::UIKitClassRules, nib::UIKitClassRuleCount, error));
  resources::Graph graph(rules, 1000);
  resources::Object *views[2];
  resources::Object *top = graph.list("NSArray");
  for (resources::Object *&view : views) {
    view = graph.make("UIView", "UIView");
    view->setInteger("UIViewSemanticContentAttribute", 1);
    top->append(view);
  }
  resources::Object *lists = graph.list("NSArray");
  for (size_t i = 0; i < nib.lists.size(); ++i) {
    resources::Object *items = graph.list("NSArray");
    for (const Storage &storage : nib.lists[i]) {
      resources::Object *value = nullptr;
      if (nib.depth) {
        value = graph.list("NSArray");
        for (int level = 0; level < nib.depth; ++level) {
          resources::Object *above = graph.list("NSArray");
          above->append(value);
          above->append(value);
          value = above;
        }
      }
      resources::Object *made =
          makeStorage(graph, views[storage.view], storage.value, value);
      items->append(made);
    }
    if (!i)
      for (const std::vector<int> &candidates : nib.masks)
        items->append(makeMask(graph, views, candidates));
    resources::Object *list =
        graph.make("_UITraitStorageList", "_UITraitStorageList");
    list->setObject("UITopLevelObject", views[0]);
    list->setObject("UITraitStorages", items);
    lists->append(list);
  }
  resources::Object *root = graph.make("NSObject", "NSObject");
  root->setObject("UINibTopLevelObjectsKey", top);
  root->setObject("UINibTraitStorageListsKey", lists);
  util::Bytes data;
  REQUIRE(resources::encodeNib(graph, *root, resources::NIB_UIKIT, data,
                               error));
  REQUIRE(ut::writeFile(path, util::toString(data)));
}

typedef std::function<void(resources::NibArchive &)> Change;

// The comparison of the NIBs, each changed by 'change' if there is one.
harness::Comparison compareNibs(const Nib &apple, const Nib &ours,
                                const Change &change = Change()) {
  const std::string a = ut::tmpDir() + "/a.nib", b = ut::tmpDir() + "/b.nib";
  makeNib(a, apple);
  makeNib(b, ours);
  if (change)
    for (const std::string &path : {a, b}) {
      resources::NibArchive archive;
      std::string content, error;
      REQUIRE(ut::readFile(path, content));
      util::Bytes data = util::toBytes(content);
      REQUIRE(resources::parseNibArchive(data, archive, error));
      change(archive);
      REQUIRE(resources::writeNibArchive(archive, data, error));
      REQUIRE(ut::writeFile(path, util::toString(data)));
    }
  harness::Comparison comparison;
  harness::compareProducts(a, b, comparison);
  return comparison;
}

harness::Comparison compare(const Storages &apple, const Storages &ours) {
  Nib a, b;
  a.lists = {apple};
  b.lists = {ours};
  return compareNibs(a, b);
}

// The objects of the class, in the order of the archive.
std::vector<size_t> findObjects(const resources::NibArchive &archive,
                                const std::string &name) {
  std::vector<size_t> found;
  for (size_t i = 0; i < archive.objects.size(); ++i)
    if (archive.classes[archive.objects[i].classIndex].name == name)
      found.push_back(i);
  return found;
}

resources::NibArchive::Value &getValue(resources::NibArchive &archive,
                                       size_t object, const std::string &key) {
  for (resources::NibArchive::Value &value : archive.objects[object].values)
    if (archive.keys[value.key] == key)
      return value;
  REQUIRE(false);
  return archive.objects[object].values.front();
}

void checkNotTolerated(const harness::Comparison &comparison) {
  CHECK(!comparison.same());
  CHECK_EQ(comparison.tolerated.count("storage copies"), 0u);
}

const Storage One = {0, 4}, Two = {1, 4}, Three = {1, 8}, Changed = {0, 5};

} // unnamed namespace

TEST("repeated trait storages may be fewer in ours") {
  const struct {
    const char *name;
    Storages apple, ours;
    size_t copies;
  } rows[] = {
      {"one for three", {One, One, One}, {One}, 2},
      {"two for four", {One, Two, One, Two, One, Two, One, Two},
       {One, Two, One, Two}, 4},
      {"one for two of one object", {One, Two, Two}, {One, Two}, 1},
      {"copies between others", {One, Two, One}, {One, Two}, 1},
  };
  for (const auto &row : rows) {
    ut::Context context(row.name);
    const harness::Comparison comparison = compare(row.apple, row.ours);
    CHECK(comparison.same());
    CHECK_EQ(comparison.tolerated.at("storage copies"), row.copies);
  }
  CHECK_EQ(compare({One, One}, {One, One}).tolerated.count("storage copies"),
           0u);
}

TEST("only true repetitions of trait storages are tolerated") {
  const struct {
    const char *name;
    Storages apple, ours;
  } rows[] = {
      {"changed record", {One, One}, {Changed}},
      {"changed record in a copy", {One, Changed}, {One}},
      {"another object that looks the same", {One, Two}, {One}},
      {"missing storage", {One, One, Two}, {One}},
      {"extra storage", {One, One}, {One, Two}},
      {"more copies in ours", {One}, {One, One}},
      {"more copies of one in ours", {One, One, Two}, {One, Two, Two}},
      {"another order", {One, Two, One, Two}, {Two, One}},
      {"other records of the property", {Two, Three, Two}, {Two, Three}},
  };
  for (const auto &row : rows) {
    ut::Context context(row.name);
    const harness::Comparison comparison = compare(row.apple, row.ours);
    CHECK(!comparison.same());
    CHECK_EQ(comparison.tolerated.count("storage copies"), 0u);
  }
}

TEST("lists that share an array of storages get no tolerance") {
  Nib apple, ours;
  apple.lists = {{One, One, One, Two}, {One}};
  ours.lists = {{One, One, Three}, {One}};
  checkNotTolerated(
      compareNibs(apple, ours, [](resources::NibArchive &archive) {
        const std::vector<size_t> lists =
            findObjects(archive, "_UITraitStorageList");
        getValue(archive, lists[1], "UITraitStorages").integer =
            getValue(archive, lists[0], "UITraitStorages").integer;
      }));
}

TEST("other records of a property in another list keep its copies") {
  Nib apple, ours;
  apple.lists = {{Two, Two}, {Three}};
  ours.lists = {{Two}, {Three}};
  checkNotTolerated(compareNibs(apple, ours));
}

TEST("an unused object that refers to a copy keeps all of them") {
  Nib apple, ours;
  apple.lists = {{One, One}};
  ours.lists = {{One}};
  checkNotTolerated(
      compareNibs(apple, ours, [](resources::NibArchive &archive) {
        const std::vector<size_t> storages =
            findObjects(archive, "_UIAttributeTraitStorage");
        resources::NibArchive::Object unused = archive.objects[storages[0]];
        for (resources::NibArchive::Value &value : unused.values)
          if (value.type == resources::NibArchive::OBJECT)
            value.integer = static_cast<int64_t>(storages.back());
        archive.objects.push_back(unused);
      }));
}

TEST("content that is shared, deep or in a cycle") {
  // Each array holds the next one twice.
  Nib apple, ours;
  apple.lists = {{One, One}};
  ours.lists = {{One}};
  apple.depth = ours.depth = 40;
  CHECK(compareNibs(apple, ours).same());
  apple.depth = ours.depth = 70;
  checkNotTolerated(compareNibs(apple, ours));
  apple.depth = ours.depth = 1;
  checkNotTolerated(
      compareNibs(apple, ours, [](resources::NibArchive &archive) {
        const size_t storage =
            findObjects(archive, "_UIAttributeTraitStorage").front();
        const size_t record =
            findObjects(archive, "_UIAttributeTraitStorageRecord").front();
        const size_t array = static_cast<size_t>(
            getValue(archive, record, "UIValue").integer);
        for (resources::NibArchive::Value &value :
             archive.objects[array].values)
          if (value.type == resources::NibArchive::OBJECT)
            value.integer = static_cast<int64_t>(storage);
      }));
}

TEST("masks with other candidates or in another order stay different") {
  Nib apple, ours;
  apple.lists = ours.lists = {{}};
  apple.masks = {{0, 1}, {0, 1}};
  ours.masks = {{0, 1}};
  CHECK(compareNibs(apple, ours).same());
  for (const std::vector<int> &candidates :
       {std::vector<int>{1, 0}, std::vector<int>{0}}) {
    ours.masks = {candidates};
    checkNotTolerated(compareNibs(apple, ours));
  }
}
