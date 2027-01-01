/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

// The tolerance of the order of the "storyboard" outlets: what it takes, and
// what stays a difference.

#include <string>
#include <sys/stat.h>
#include <vector>

#include "common/base/util/file.h"
#include "common/formats/resources/nib-encoder.h"
#include "harness/compare.h"
#include "nib/class-rules.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// A connection between two of these objects: a controller with two children,
// their storyboard proxies, a view, another proxy and the owner.
const int Proxy = 3, View = 6, OtherProxy = 7, Owner = 8;

struct Connection {
  const char *label;
  int source, destination;
};

typedef std::vector<Connection> Connections;

// A NIB with these objects and connections, in this order. With 'referred'
// the controller also refers to the connection of that place.
void makeNib(const std::string &path, const Connections &connections,
             int referred) {
  resources::ClassRules rules;
  std::string error;
  REQUIRE(rules.parse(nib::UIKitClassRules, nib::UIKitClassRuleCount, error));
  resources::Graph graph(rules, 1000);
  const auto makeProxy = [&](const std::string &identifier) {
    resources::Object *proxy = graph.make("UIProxyObject", "UIProxyObject");
    proxy->setObject("UIProxiedObjectIdentifier",
                     graph.text("NSString", identifier));
    return proxy;
  };
  resources::Object *top = graph.list("NSArray");
  std::vector<resources::Object *> objects;
  objects.push_back(
      graph.make("UINavigationController", "UINavigationController"));
  for (int i = 1; i < 3; ++i)
    objects.push_back(graph.make("UIViewController", "UIViewController"));
  for (int i = 0; i < 3; ++i)
    objects.push_back(makeProxy("UIStoryboardPlaceholder"));
  objects.push_back(graph.make("UIView", "UIView"));
  objects.push_back(makeProxy("UpstreamPlaceholder-1"));
  objects.push_back(makeProxy("IBFilesOwner"));
  for (resources::Object *object : objects)
    top->append(object);
  resources::Object *children = graph.list("NSMutableArray");
  children->append(objects[1]);
  children->append(objects[2]);
  objects[0]->setObject("UIChildViewControllers", children);
  resources::Object *list = graph.list("NSArray");
  int place = 0;
  for (const Connection &read : connections) {
    resources::Object *connection = graph.make("UIRuntimeOutletConnection",
                                               "UIRuntimeOutletConnection");
    connection->setObject("UILabel", graph.text("NSString", read.label));
    connection->setObject("UISource", objects[read.source]);
    connection->setObject("UIDestination", objects[read.destination]);
    list->append(connection);
    if (place++ == referred)
      objects[0]->setObject("UINavigationItem", connection);
  }
  resources::Object *root = graph.make("NSObject", "NSObject");
  root->setObject("UINibTopLevelObjectsKey", top);
  root->setObject("UINibConnectionsKey", list);
  util::Bytes data;
  REQUIRE(resources::encodeNib(graph, *root, resources::NIB_UIKIT, data,
                               error));
  REQUIRE(ut::writeFile(path, util::toString(data)));
}

// The comparison of the two NIBs in folders with these names.
harness::Comparison compare(const Connections &apple, const Connections &ours,
                            const char *folder = ".storyboardc",
                            int referred = -1) {
  const std::string a = ut::tmpDir() + "/a" + folder,
                    b = ut::tmpDir() + "/b" + folder;
  for (const std::string &path : {a, b})
    mkdir(path.c_str(), 0777);
  makeNib(a + "/x.nib", apple, referred);
  makeNib(b + "/x.nib", ours, referred);
  harness::Comparison comparison;
  harness::compareProducts(a, b, comparison);
  return comparison;
}

const char *const Name = "storyboard outlet order";
const Connection First = {"storyboard", 0, Proxy},
                 Second = {"storyboard", 1, Proxy + 1},
                 Third = {"storyboard", 2, Proxy + 2},
                 Scene = {"sceneViewController", Owner, 0};
const Connections Apple = {First, Second, Third, Scene};

void checkDifferent(const harness::Comparison &comparison) {
  CHECK(!comparison.same());
  CHECK_EQ(comparison.tolerated.count(Name), 0u);
}

} // unnamed namespace

TEST("the storyboard outlets of a controller may have another order") {
  const harness::Comparison equal = compare(Apple, Apple);
  CHECK(equal.same());
  CHECK_EQ(equal.tolerated.count(Name), 0u);
  // Also that of the principal controller moves.
  for (const Connections &ours : {Connections{Second, First, Third, Scene},
                                  Connections{Third, Second, First, Scene}}) {
    const harness::Comparison comparison = compare(Apple, ours);
    CHECK(comparison.same());
    CHECK_EQ(comparison.tolerated.at(Name), 1u);
  }
}

TEST("only the order of the same storyboard outlets is tolerated") {
  const Connection swapped1 = {"storyboard", 0, Proxy + 1},
                   swapped0 = {"storyboard", 1, Proxy},
                   other1 = {"storyboarD", 0, Proxy},
                   other2 = {"storyboarD", 1, Proxy + 1},
                   fromView = {"storyboard", View, Proxy},
                   toView = {"storyboard", 0, View},
                   toOther = {"storyboard", 0, OtherProxy};
  const struct {
    const char *name;
    Connections apple, ours;
  } rows[] = {
      {"swapped destinations", Apple, {swapped0, swapped1, Third, Scene}},
      {"a missing pair", Apple, {Second, First, Scene}},
      {"an additional pair", {First, Second, Scene},
       {Third, Second, First, Scene}},
      {"a repeated pair", {First, First, Second, Scene},
       {Second, First, First, Scene}},
      {"another connection in the block", Apple,
       {Second, Scene, First, Third}},
      {"the block in another place", Apple, {Scene, Second, First, Third}},
      {"the same place, not the start", {Scene, First, Second},
       {Scene, Second, First}},
      {"another label", {other1, other2, Scene}, {other2, other1, Scene}},
      {"the NIB of a view", {First, Second}, {Second, First}},
      {"a source that is no controller", {fromView, Second, Scene},
       {Second, fromView, Scene}},
      {"a destination that is no proxy", {toView, Second, Scene},
       {Second, toView, Scene}},
      {"a destination that is another proxy", {toOther, Second, Scene},
       {Second, toOther, Scene}},
  };
  for (const auto &row : rows) {
    ut::Context context(row.name);
    checkDifferent(compare(row.apple, row.ours));
  }
}

TEST("outlets that something else refers to keep their places") {
  checkDifferent(compare(Apple, {Second, First, Third, Scene},
                         ".storyboardc", 0));
}

TEST("a XIB gets no tolerance of the order of storyboard outlets") {
  checkDifferent(
      compare(Apple, {Second, First, Third, Scene}, ".nibs"));
}
