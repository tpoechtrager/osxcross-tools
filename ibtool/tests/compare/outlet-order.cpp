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

// A connection from one of three controllers to one of three proxies.
struct Connection {
  const char *label;
  int source, destination;
};

typedef std::vector<Connection> Connections;

// A NIB with these objects and connections, in this order.
void makeNib(const std::string &path, const Connections &connections) {
  resources::ClassRules rules;
  std::string error;
  REQUIRE(rules.parse(nib::UIKitClassRules, nib::UIKitClassRuleCount, error));
  resources::Graph graph(rules, 1000);
  resources::Object *top = graph.list("NSArray");
  resources::Object *controllers[3], *proxies[3];
  for (int i = 0; i < 3; ++i) {
    proxies[i] = graph.make("UIProxyObject", "UIProxyObject");
    proxies[i]->setObject(
        "UIProxiedObjectIdentifier",
        graph.text("NSString", "Proxy" + std::to_string(i)));
    controllers[i] = graph.make("UIViewController", "UIViewController");
    top->append(proxies[i]);
    top->append(controllers[i]);
  }
  resources::Object *list = graph.list("NSArray");
  for (const Connection &read : connections) {
    resources::Object *connection = graph.make("UIRuntimeOutletConnection",
                                               "UIRuntimeOutletConnection");
    connection->setObject("UILabel", graph.text("NSString", read.label));
    connection->setObject("UISource", controllers[read.source]);
    connection->setObject("UIDestination", proxies[read.destination]);
    list->append(connection);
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
                            const char *folder = ".storyboardc") {
  const std::string a = ut::tmpDir() + "/a" + folder,
                    b = ut::tmpDir() + "/b" + folder;
  for (const std::string &path : {a, b})
    mkdir(path.c_str(), 0777);
  makeNib(a + "/x.nib", apple);
  makeNib(b + "/x.nib", ours);
  harness::Comparison comparison;
  harness::compareProducts(a, b, comparison);
  return comparison;
}

const char *const Name = "storyboard outlet order";
const Connection First = {"storyboard", 0, 0}, Second = {"storyboard", 1, 1},
                 Third = {"storyboard", 2, 2},
                 Scene = {"sceneViewController", 0, 1};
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
  const Connection swapped1 = {"storyboard", 0, 1},
                   swapped0 = {"storyboard", 1, 0},
                   other1 = {"storyboarD", 0, 0},
                   other2 = {"storyboarD", 1, 1};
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
  };
  for (const auto &row : rows) {
    ut::Context context(row.name);
    checkDifferent(compare(row.apple, row.ours));
  }
}

TEST("a XIB gets no tolerance of the order of storyboard outlets") {
  checkDifferent(
      compare(Apple, {Second, First, Third, Scene}, ".nibs"));
}
