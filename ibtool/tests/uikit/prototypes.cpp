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

// Prototype cells and reusable views: their keys and NIBs, and what the
// program refuses about them.

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "common/base/util/text.h"
#include "harness/compare.h"
#include "harness/nib-query.h"
#include "nib/builder.h"
#include "nib/class-rules.h"
#include "test-framework/files.h"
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

// Compiles the storyboard with two table view prototypes and one collection
// view with cell, header and footer, after replacing each first part of
// 'changes' with its second.
void checkRefused(
    const std::vector<std::pair<std::string, std::string>> &changes,
    const char *message) {
  std::string text = harness::readData("ios/prototypes.storyboard");
  for (const auto &change : changes) {
    ut::Context context(change.first);
    const size_t at = text.find(change.first);
    REQUIRE(at != std::string::npos);
    text.replace(at, change.first.size(), change.second);
  }
  const harness::Result result = harness::compile(
      "x.storyboard", text,
      {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
  ut::Context context(result.out);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, message);
  CHECK(result.out.find("Internal error") == std::string::npos);
}

} // unnamed namespace

TEST("what was not measured about prototypes is refused") {
  checkRefused({{"reuseIdentifier=\"one\"", ""}},
               "as a prototype without a reuse identifier");
  checkRefused({{"key=\"sectionHeaderView\"", "key=\"other\""}},
               "as a prototype is not supported here");
  checkRefused({{"reuseIdentifier=\"foot\"", "reuseIdentifier=\"head\""}},
               "with the reuse identifier of another prototype");
  const std::string label = "<accessibility key=\"accessibilityConfiguration\" "
                            "label=\"a\"/>";
  checkRefused({{"id=\"lab-aa-one\">", "id=\"lab-aa-one\">" + label},
                {"id=\"btn-aa-one\">", "id=\"btn-aa-one\">" + label}},
               "More than one view with accessibility in a prototype");
}

TEST("what was not measured about connections of prototypes is refused") {
  const char *const message = "of or to a prototype is not supported";
  const std::string outlet = "property=\"title\" destination=\"lab-aa-one\"";
  // An outlet to the First Responder, and one into another prototype.
  for (const char *other : {"fr0", "lab-aa-hea"})
    checkRefused({{outlet, std::string("property=\"title\" destination=\"") +
                               other + "\""}},
                 message);
  // One from the controller into a prototype.
  checkRefused({{"destination=\"tbl-aa-aaa\" id=\"out-aa-ctl\"",
                 "destination=\"lab-aa-one\" id=\"out-aa-ctl\""}},
               message);
  checkRefused({{"<outlet property=\"title\"",
                 "<outletCollection property=\"many\" "
                 "destination=\"tbl-aa-aaa\" "
                 "collectionClass=\"NSMutableArray\" id=\"many-one\"/>"
                 "<outlet property=\"title\""}},
               message);
  // Connections of one name in two prototypes to two new outside objects.
  checkRefused({{"<tapGestureRecognizer id=\"tap-aa-aaa\">",
                 "<tapGestureRecognizer id=\"tap-bb-aaa\"/>"
                 "<tapGestureRecognizer id=\"tap-aa-aaa\">"},
                {"<outlet property=\"root\"",
                 "<outlet property=\"recognizer\" destination=\"tap-bb-aaa\" "
                 "id=\"rec-two\"/><outlet property=\"root\""}},
               "that differ only in the object outside");
}

TEST("only a table view cell has a segue of its accessory") {
  checkRefused({{"<outlet property=\"delegate\" destination=\"vc0\" "
                 "id=\"out-aa-col\"/>",
                 "<segue destination=\"vc0\" kind=\"show\" "
                 "trigger=\"accessoryAction\" id=\"seg-col\"/>"}},
               "trigger");
}

TEST("the prototypes of a view in the order of the document") {
  document::Document document;
  parse(wrap("<tableView id=\"t\"><prototypes>" +
             cell("tableViewCell", "b") + cell("tableViewCell", "a") +
             "</prototypes></tableView>"),
        document);
  document::Problems problems;
  CHECK_EQ(keys(uikit::readPrototypes(*document.find("t"), problems)),
           std::vector<std::string>({"b", "a"}));
  CHECK(problems.empty());
}

TEST("a prototype without a reuse identifier is refused") {
  document::Document document;
  parse(wrap("<tableView id=\"t\"><prototypes><tableViewCell id=\"none\"/>" +
             cell("tableViewCell", "") + "</prototypes></tableView>"),
        document);
  document::Problems problems;
  CHECK(uikit::readPrototypes(*document.find("t"), problems).empty());
  CHECK_EQ(problems.get().size(), 2u);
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
                           {"x", "UICollectionElementKindSectionHeader/y",
                            "UICollectionElementKindSectionFooter/x"}));
  REQUIRE(list.size() == 3);
  CHECK(!list[0].supplementary);
  CHECK(list[1].supplementary && list[2].supplementary);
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
  nibs[1] = {{node, "b", false}, util::toBytes("b"),
             {{"UpstreamPlaceholder-1", owner}}};
  nibs[2] = {{node, "a", false}, util::toBytes("a"), {}};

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

  std::vector<uikit::PrototypeNib> mixed;
  for (const char *key : {"b", "a9", "a10", "_x", "Z", "a"})
    mixed.push_back({{node, key, false}, util::toBytes(key), {}});
  resources::Object *sorted = graph.make("UITableView", "UITableView");
  uikit::setPrototypeNibs(*sorted, true, mixed, graph);
  const resources::Object *ordered =
      get(*sorted, "UITableViewCellPrototypeNibs");
  REQUIRE(ordered);
  CHECK_EQ(entries(*ordered),
           std::vector<std::string>(
               {"Z=Z", "_x=_x", "a=a", "a10=a10", "a9=a9", "b=b"}));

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

TEST("a content view of a prototype without constraints gets none") {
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
  const Compiled unconstrained(filled, true), with(constrained, true);
  CHECK(unconstrained.problems.empty());
  CHECK(!get(*unconstrained.object, "UIViewAutolayoutConstraints"));
  CHECK(with.problems.empty());
  CHECK(get(*with.object, "UIViewAutolayoutConstraints"));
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

TEST("an outlet for a template that a segue of the cell has is refused") {
  checkRefused({{"<outlet property=\"delegate\" destination=\"vc0\" "
                 "id=\"out-aa-col\"/>",
                 "<outlet property=\"selectionSegueTemplate\" "
                 "destination=\"vc0\" id=\"out-aa-col\"/>"
                 "<segue destination=\"vc0\" kind=\"show\" id=\"seg-col\"/>"}},
               "is a second outlet \"selectionSegueTemplate\"");
}

TEST("outlet collections of several objects in a prototype are refused") {
  const auto collection = [](const char *id) {
    return std::string("<outletCollection property=\"many\" "
                       "destination=\"lab-aa-one\" "
                       "collectionClass=\"NSMutableArray\" id=\"") +
           id + "\"/>";
  };
  checkRefused({{"<outlet property=\"title\"",
                 collection("many-one") + "<outlet property=\"title\""},
                {"<action selector=\"more:\"",
                 collection("many-two") + "<action selector=\"more:\""}},
               "Outlet collections of several objects in a prototype");
}

TEST("the order of connections of a prototype NIB is compared") {
  const auto compileCollections = [](const char *first, const char *second,
                                     const std::string &path) {
    const auto collection = [](const std::string &property) {
      return "<outletCollection property=\"" + property +
             "\" destination=\"lab-aa-one\" "
             "collectionClass=\"NSMutableArray\" id=\"c-" +
             property + "\"/>";
    };
    std::string text = harness::readData("ios/prototypes.storyboard");
    const size_t at = text.find("<outlet property=\"title\"");
    REQUIRE(at != std::string::npos);
    text.insert(at, collection(first) + collection(second));
    REQUIRE(harness::compile("x.storyboard", text,
                             {"--target-device", "iphone",
                              "--minimum-deployment-target", "17.0"})
                .status == 0);
    const std::string out = ut::tmpDir() + "/out/x.storyboardc";
    REQUIRE(std::rename(out.c_str(), path.c_str()) == 0);
  };
  const std::string a = ut::tmpDir() + "/a.storyboardc",
                    b = ut::tmpDir() + "/b.storyboardc";
  compileCollections("one", "two", a);
  compileCollections("two", "one", b);
  harness::Comparison comparison;
  harness::compareProducts(a, b, comparison);
  CHECK(!comparison.same());
}
