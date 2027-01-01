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

// Prototype cells and reusable views. The program refuses them until their
// NIBs are made, so this calls what will make them.

#include <memory>
#include <string>
#include <vector>

#include "common/base/util/text.h"
#include "nib/builder.h"
#include "nib/class-rules.h"
#include "test-framework/test.h"
#include "uikit/constraints.h"
#include "uikit/elements.h"
#include "uikit/prototypes.h"
#include "uikit/walk.h"

namespace {

void parse(const std::string &text, document::Document &document) {
  document::Problems problems;
  document.parse(util::toBytes(text), problems);
  for (const auto &problem : problems.get())
    CHECK_EQ(problem.message, "");
  REQUIRE(problems.empty());
}

std::string wrap(const std::string &elements) {
  return "<document>" + elements + "</document>";
}

std::string cell(const std::string &element, const std::string &identifier,
                 const std::string &attributes = "") {
  static int count = 0;
  return "<" + element + " reuseIdentifier=\"" + identifier + "\" id=\"p" +
         std::to_string(++count) + "\" " + attributes + "/>";
}

std::vector<std::string> keys(const std::vector<uikit::Prototype> &list) {
  std::vector<std::string> result;
  for (const uikit::Prototype &prototype : list)
    result.push_back(prototype.key);
  return result;
}

std::vector<std::string> names(const resources::Object &object) {
  std::vector<std::string> result;
  for (const resources::Object::Member &member : object.getMembers())
    result.push_back(object.getRule()->keys[member.key].name);
  return result;
}

const resources::Object *get(const resources::Object &object,
                             const std::string &name) {
  for (const resources::Object::Member &member : object.getMembers())
    if (object.getRule()->keys[member.key].name == name)
      return member.object;
  return nullptr;
}

// The bytes of a string or data object.
std::string bytes(const resources::Object &object) {
  for (const resources::Object::Member &member : object.getMembers())
    if (object.getRule()->keys[member.key].name == "NS.bytes")
      return util::toString(member.data);
  return "";
}

// Each entry of a dictionary of NIBs as "<key>=<payload>", with "!" for one
// without captureEnclosingNIBBundleOnDecode.
std::vector<std::string> entries(const resources::Object &dictionary) {
  std::vector<std::string> result;
  const auto &items = dictionary.getItems();
  for (size_t i = 0; i + 1 < items.size(); i += 2) {
    const resources::Object *data = get(*items[i + 1], "archiveData");
    bool captures = false;
    for (const auto &member : items[i + 1]->getMembers())
      captures = captures || (items[i + 1]->getRule()->keys[member.key].name ==
                                  "captureEnclosingNIBBundleOnDecode" &&
                              member.integer == 1);
    result.push_back(bytes(*items[i]) + "=" + (data ? bytes(*data) : "?") +
                     (captures ? "" : "!"));
  }
  return result;
}

resources::ClassRules &rules() {
  static resources::ClassRules parsed;
  static std::string error;
  static const bool Ok = parsed.parse(nib::UIKitClassRules,
                                      nib::UIKitClassRuleCount, error);
  REQUIRE(Ok);
  return parsed;
}

// The object of the only element of 'text' in the NIB of a prototype of a
// storyboard with safe areas, or in another NIB of it.
struct Compiled {
  document::Document document;
  document::Problems problems;
  document::Head head;
  target::Target target;
  nib::Frames frames;
  nib::Part part;
  nib::Pass pass;
  std::unique_ptr<nib::Builder> builder;
  resources::Object *object;

  Compiled(const std::string &text, bool prototype)
      : pass{document,        head,
             target,          rules(),
             resources::NIB_UIKIT,
             uikit::Elements, uikit::ElementCount,
             problems,        frames},
        object(nullptr) {
    target.deployment = target::Version(17, 0);
    head.ios = head.storyboard = head.safeAreas = true;
    parse(wrap("<objects>" + text + "</objects>"), document);
    const document::Node &root =
        *document.getRoot().getChildren()[0]->getChildren()[0];
    readFrames(root);
    part.roots = {&root};
    builder.reset(new nib::Builder(pass, part, prototype));
    uikit::findConstrained(root, *builder);
    object = builder->compile(root);
    REQUIRE(object);
  }

  void readFrames(const document::Node &node) {
    frames.read(node, true, problems);
    for (const document::Node *child : node.getChildren())
      readFrames(*child);
  }

  // The layout guides that the walk lists for the root.
  size_t countGuides() const {
    size_t count = 0;
    const auto *note = static_cast<const uikit::Note *>(
        builder->findNote(*part.roots[0]));
    REQUIRE(note);
    for (const resources::Object *item : note->references)
      count += item->getClassName() == "UILayoutGuide";
    return count;
  }
};

const char *const Rect = "<rect key=\"frame\" x=\"0\" y=\"0\" "
                         "width=\"100\" height=\"50\"/>";

std::string collectionCell(const std::string &content) {
  return std::string("<collectionViewCell id=\"c\">") + Rect +
         "<collectionViewCellContentView key=\"contentView\" id=\"v\">" +
         Rect + content +
         "</collectionViewCellContentView></collectionViewCell>";
}

} // unnamed namespace

TEST("prototypes are ordered by the bytes of their keys") {
  document::Document document;
  parse(wrap("<tableView id=\"t\"><prototypes>" +
             cell("tableViewCell", "b") + cell("tableViewCell", "a9") +
             cell("tableViewCell", "a10") + cell("tableViewCell", "_x") +
             cell("tableViewCell", "Z") + cell("tableViewCell", "a") +
             "<tableViewCell id=\"none\"/>" + cell("tableViewCell", "") +
             "</prototypes></tableView>"),
        document);
  document::Problems problems;
  const std::vector<uikit::Prototype> list =
      uikit::readPrototypes(*document.find("t"), problems);
  CHECK(problems.empty());
  // One without a reuse identifier gets no NIB.
  CHECK_EQ(keys(list),
           std::vector<std::string>({"Z", "_x", "a", "a10", "a9", "b"}));
}

TEST("a collection view has cells and supplementary views") {
  document::Document document;
  parse(wrap("<collectionView id=\"c\"><cells>" +
             cell("collectionViewCell", "x") + "</cells>" +
             cell("collectionReusableView", "y",
                  "key=\"sectionHeaderView\"") +
             cell("collectionReusableView", "x",
                  "key=\"sectionFooterView\"") +
             "</collectionView>"),
        document);
  document::Problems problems;
  const std::vector<uikit::Prototype> list =
      uikit::readPrototypes(*document.find("c"), problems);
  CHECK(problems.empty());
  CHECK_EQ(keys(list), std::vector<std::string>(
                           {"UICollectionElementKindSectionFooter/x",
                            "UICollectionElementKindSectionHeader/y", "x"}));
  REQUIRE(list.size() == 3);
  CHECK(list[0].supplementary && list[1].supplementary);
  CHECK(!list[2].supplementary);
}

TEST("prototypes with one key or a key that is not ASCII are refused") {
  for (const char *second : {"x", "\xc3\x84"}) {
    document::Document document;
    parse(wrap("<tableView id=\"t\"><prototypes>" +
               cell("tableViewCell", "x") +
               "<tableViewCell id=\"o\" reuseIdentifier=\"" + second +
               "\"/></prototypes></tableView>"),
          document);
    document::Problems problems;
    uikit::readPrototypes(*document.find("t"), problems);
    CHECK(!problems.empty());
  }
}

TEST("the dictionaries of the prototypes") {
  document::Document document;
  parse(wrap("<view id=\"v\"/>"), document);
  const document::Node *node = document.find("v");
  resources::Graph graph(rules());
  resources::Object *owner = graph.make("UIProxyObject", "UIProxyObject");
  std::vector<uikit::PrototypeNib> nibs(3);
  nibs[0] = {{node, "UICollectionElementKindSectionHeader/h", true},
             util::toBytes("h"), {}};
  nibs[1] = {{node, "a", false}, util::toBytes("a"), {}};
  nibs[2] = {{node, "b", false}, util::toBytes("b"),
             {{"UpstreamPlaceholder-1", owner}}};

  resources::Object *collection =
      graph.make("UICollectionView", "UICollectionView");
  uikit::setPrototypeNibs(*collection, false, nibs, graph);
  CHECK_EQ(names(*collection),
           std::vector<std::string>(
               {"UICollectionViewCellPrototypeNibExternalObjects",
                "UICollectionViewSupplementaryViewPrototypeNibExternalObjects",
                "UICollectionViewCellNibDict",
                "UICollectionViewSupplementaryViewNibDict"}));
  const resources::Object *cells =
      get(*collection, "UICollectionViewCellNibDict");
  REQUIRE(cells && cells->getItems().size() == 4);
  CHECK_EQ(cells->getItems()[1]->getClassName(), "UINib");
  CHECK_EQ(entries(*cells), std::vector<std::string>({"a=a", "b=b"}));
  const resources::Object *views =
      get(*collection, "UICollectionViewSupplementaryViewNibDict");
  REQUIRE(views);
  CHECK_EQ(entries(*views), std::vector<std::string>(
                             {"UICollectionElementKindSectionHeader/h=h"}));
  const resources::Object *external =
      get(*collection, "UICollectionViewCellPrototypeNibExternalObjects");
  REQUIRE(external && external->getItems().size() == 4);
  CHECK_EQ(bytes(*external->getItems()[0]), "a");
  CHECK_EQ(bytes(*external->getItems()[2]), "b");
  CHECK(external->getItems()[1]->getItems().empty());
  REQUIRE(external->getItems()[3]->getItems().size() == 2);
  CHECK_EQ(bytes(*external->getItems()[3]->getItems()[0]),
           "UpstreamPlaceholder-1");
  CHECK(external->getItems()[3]->getItems()[1] == owner);

  // A kind without prototypes has neither of its two.
  resources::Object *table = graph.make("UITableView", "UITableView");
  uikit::setPrototypeNibs(*table, true, {nibs[1]}, graph);
  CHECK_EQ(names(*table), std::vector<std::string>(
                              {"UITableViewCellPrototypeNibs",
                               "UITableViewCellPrototypeNibExternalObjects"}));
  resources::Object *bare = graph.make("UITableView", "UITableView");
  uikit::setPrototypeNibs(*bare, true, {}, graph);
  CHECK(bare->getMembers().empty());
  CHECK_EQ(graph.getError(), "");
}

TEST("an empty content view of a prototype has no constraints") {
  const std::string empty = collectionCell("<subviews/>");
  const Compiled prototype(empty, true), whole(empty, false);
  CHECK(prototype.problems.empty());
  CHECK(!get(*prototype.object, "UIViewAutolayoutConstraints"));
  CHECK(whole.problems.empty());
  CHECK(get(*whole.object, "UIViewAutolayoutConstraints"));
  const std::string filled =
      collectionCell(std::string("<subviews><view id=\"s\">") + Rect +
                     "</view></subviews>");
  const std::string constrained = collectionCell(
      "<constraints><constraint firstAttribute=\"height\" constant=\"50\" "
      "id=\"k\"/></constraints>");
  for (const std::string &text : {filled, constrained}) {
    const Compiled cell(text, true);
    CHECK(cell.problems.empty());
    CHECK(get(*cell.object, "UIViewAutolayoutConstraints"));
  }
}

TEST("a supplementary view of a prototype without a safe area has a guide") {
  const std::string view =
      std::string("<collectionReusableView id=\"r\">") + Rect +
      "</collectionReusableView>";
  const Compiled prototype(view, true), whole(view, false);
  CHECK(prototype.problems.empty());
  CHECK_EQ(prototype.countGuides(), 1u);
  CHECK(whole.problems.empty());
  CHECK_EQ(whole.countGuides(), 0u);
}

TEST("a constraint of a prototype can name the margin of its content view") {
  const std::string cell = collectionCell(
      std::string("<subviews><view id=\"s\" "
                  "translatesAutoresizingMaskIntoConstraints=\"NO\">") +
      Rect +
      "</view></subviews><constraints><constraint firstItem=\"s\" "
      "firstAttribute=\"leading\" secondItem=\"v\" "
      "secondAttribute=\"leadingMargin\" id=\"k\"/></constraints>");
  CHECK(Compiled(cell, true).problems.empty());
  // Not measured for the view of a controller.
  CHECK(!Compiled(cell, false).problems.empty());
}
