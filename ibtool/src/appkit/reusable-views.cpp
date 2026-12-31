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

// The reusable views of a table and their NIBs.

#include "appkit/reusable-views.h"

#include <algorithm>
#include <functional>
#include <map>
#include <set>

#include "appkit/elements.h"
#include "appkit/inspector-connectors.h"
#include "appkit/object-data.h"
#include "appkit/views.h"

namespace appkit {

namespace {

// The frame of the view in its NIB is that of the one in the outer NIB, and
// there it has the identifier that it is reused by, given or not.
struct IdentifierNote : nib::Note {
  explicit IdentifierNote(const std::string &identifier)
      : identifier(identifier) {}
  std::string identifier;
};

std::string getText(const document::Node &node, const char *attribute) {
  const std::string *value = document::findValue(node, attribute);
  return value ? *value : std::string();
}

void collect(const document::Node &node,
             std::vector<const document::Node *> &nodes) {
  nodes.push_back(&node);
  for (const document::Node *child : node.getChildren())
    collect(*child, nodes);
}

// Apple's ibtool has the connections of one kind in another order from run to
// run if they start at several objects, and it drops those that leave the
// view.
void checkConnections(const std::vector<ReusableView> &views,
                      nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  // Which view each node and each id is in, counted from 1.
  std::map<const document::Node *, size_t> viewOfNode;
  std::map<std::string, size_t> viewOfID;
  for (size_t i = 0; i < views.size(); ++i) {
    std::vector<const document::Node *> inside;
    collect(*views[i].view, inside);
    for (const document::Node *node : inside) {
      viewOfNode[node] = i + 1;
      if (!node->getID().empty())
        viewOfID[node->getID()] = i + 1;
    }
  }

  std::vector<const document::Node *> all;
  collect(builder.getPass().document.getRoot(), all);
  std::map<std::pair<size_t, std::string>, const document::Node *> sources;
  std::vector<size_t> toolTips(views.size() + 1);
  for (const document::Node *node : all) {
    const auto at = viewOfNode.find(node);
    const size_t in = at == viewOfNode.end() ? 0 : at->second;
    if (in &&
        (!getText(*node, "toolTip").empty() ||
         (node->getName() == "string" && node->getKey() == "toolTip")) &&
        ++toolTips[in] > 1)
      document::Reader(*views[in - 1].view, problems)
          .refuseElement("with several tool tips is not supported");
    const std::string &kind = node->getName();
    if (kind != "outlet" && kind != "action" && kind != "binding")
      continue;
    const auto to = viewOfID.find(
        getText(*node, kind == "action" ? "target" : "destination"));
    if (in != (to == viewOfID.end() ? 0 : to->second)) {
      document::Reader(*node, problems)
          .refuseElement("that leaves a prototype view or enters one is not "
                         "supported");
      continue;
    }
    if (!in)
      continue;
    // The element around <connections> is the source.
    const document::Node *source = node->getParent()->getParent();
    const auto first = sources.emplace(std::make_pair(in, kind), source);
    if (first.first->second != source)
      document::Reader(*node, problems)
          .refuseElement("is a second of its kind in a prototype view that "
                         "starts at another object, which is not supported");
  }
}

// Apple's ibtool writes some views of a NIB of a prototype view in another
// way; these are the ones that were compared.
void checkViews(const document::Node &view, nib::Builder &builder) {
  const char *const known[] = {"button",       "buttonCell",    "imageCell",
                               "imageView",    "tableCellView", "textField",
                               "textFieldCell"};
  std::vector<const document::Node *> inside;
  collect(view, inside);
  const nib::Pass &pass = builder.getPass();
  for (const document::Node *node : inside) {
    const std::string &name = node->getName();
    if (nib::findElement(pass.elements, pass.elementCount, name) &&
        std::find(std::begin(known), std::end(known), name) == std::end(known))
      document::Reader(*node, pass.problems)
          .refuseElement("in a prototype view is not supported");
    // Check boxes and radio buttons differ there, with macOS 15.0 at least.
    const std::string type =
        name == "buttonCell" ? getText(*node, "type") : std::string();
    if (name == "buttonCell" && type != "push" && type != "square" &&
        type != "bevel")
      document::Reader(*node, pass.problems)
          .refuseElement("of this type in a prototype view is not supported");
  }
}

util::Bytes compileView(const ReusableView &view, nib::Builder &outer) {
  const nib::Pass &pass = outer.getPass();
  // A refused view is not compiled: that can be work without an end, and the
  // problems already fail the document.
  if (!pass.problems.empty())
    return util::Bytes();
  nib::Part part;
  part.roots.push_back(view.view);
  nib::Builder builder(pass, part, /*prototype=*/true);
  for (const auto &frame : view.frames)
    builder.setFrame(*frame.first, frame.second);
  builder.setNote(*view.view, std::unique_ptr<nib::Note>(
                                  new IdentifierNote(view.identifier)));
  if (!builder.compile(*view.view))
    return util::Bytes();
  refuseInspectorElements(builder);
  // The connectors that stack views add were not measured here.
  if (!builder.getEarlyConnectors().empty() ||
      !builder.getAttributeConnectors().empty())
    document::Reader(*view.view, pass.problems)
        .refuseElement("with such a view in it is not supported");

  // The view, then what is in it. Below macOS 15.0, Apple's ibtool has the
  // subviews from the last to the first.
  const bool reverse = pass.target.deployment < target::Version(15, 0);
  const auto objects = [&](ObjectData &data) {
    data.owner = makeStandIn(builder, "NSObject");
    const std::function<void(const document::Node &)> add =
        [&](const document::Node &node) {
          if (builder.findObject(node))
            addObject(node, builder, data);
          const auto &children = node.getChildren();
          const bool views = reverse && node.getName() == "subviews";
          for (size_t i = 0; i < children.size(); ++i)
            add(*children[views ? children.size() - 1 - i : i]);
        };
    add(*view.view);
    data.objects.push_back(makeStandIn(builder, "NSApplication"));
    data.parents.push_back(nullptr);
  };
  util::Bytes bytes;
  if (!writeNib(builder, nullptr, objects, bytes))
    return util::Bytes();
  return bytes;
}

} // unnamed namespace

void checkReusableViews(const std::vector<ReusableView> &views,
                        nib::Builder &builder) {
  if (views.empty())
    return;
  for (const ReusableView &view : views)
    checkViews(*view.view, builder);
  checkConnections(views, builder);
}

resources::Object *makeReusableViewNibs(const std::vector<ReusableView> &views,
                                        nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  std::vector<const ReusableView *> sorted;
  for (const ReusableView &view : views)
    sorted.push_back(&view);
  std::sort(sorted.begin(), sorted.end(),
            [](const ReusableView *a, const ReusableView *b) {
              return a->identifier < b->identifier;
            });
  resources::Object *nibs = graph.dictionary("NSMutableDictionary");
  for (const ReusableView *view : sorted) {
    resources::Object *nib = graph.make("NSNib", "NSNib");
    nib->setObject("NSNibFileData",
                   graph.data("NSData", compileView(*view, builder)));
    nib->setBoolean("NSNibFileIsKeyed", true);
    nib->setBoolean("NSNibFileUseParentBundle", true);
    nib->setObject("NSNibFileImages", nullptr);
    nib->setObject("NSNibFileSounds", nullptr);
    nibs->append(graph.text("NSString", view->identifier), nib);
  }
  return nibs;
}

void fillTableCellView(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder) {
  const ViewClass view = {readFocusRing(reader), 250, 250, false};
  fillViewKeys(reader, object, view, builder);
  // In the NIB of the prototype, it has the identifier of its column too.
  std::string identifier = reader.text("identifier", "");
  if (const auto *note = static_cast<const IdentifierNote *>(
          builder.findNote(reader.getNode())))
    identifier = note->identifier;
  if (!identifier.empty())
    object.setObject("NSReuseIdentifierKey",
                     builder.getGraph().text("NSString", identifier));
}

} // namespace appkit
