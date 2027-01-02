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

#include "uikit/stack-views.h"

#include <cfloat>
#include <vector>

#include "uikit/views.h"

namespace uikit {

namespace {

const document::Choice Axes[] = {
    {"horizontal", 0}, {"vertical", 1}, {nullptr, 0}};

const document::Choice Alignments[] = {
    {"fill", 0},          {"top", 1},    {"leading", 1},
    {"firstBaseline", 2}, {"center", 3}, {"bottom", 4},
    {"trailing", 4},      {"lastBaseline", 5}, {nullptr, 0}};

const document::Choice Distributions[] = {
    {"fill", 0},         {"fillEqually", 1},    {"fillProportionally", 2},
    {"equalSpacing", 3}, {"equalCentering", 4}, {nullptr, 0}};

} // unnamed namespace

bool readSpacing(document::Reader &reader, double &spacing) {
  const bool given = reader.has("spacing") || reader.has("spacingType");
  spacing = reader.number("spacing", 0);
  if (reader.has("spacingType")) {
    reader.expect("spacingType", "standard");
    if (reader.has("spacing"))
      reader.refuse("spacing");
    // The smallest float stands for the usual space.
    spacing = FLT_MIN;
  }
  return given;
}

int64_t readStackChoice(document::Reader &reader, const std::string &name) {
  const document::Choice *choices = name == "axis" ? Axes
                                    : name == "alignment" ? Alignments
                                                          : Distributions;
  return reader.choice(name.c_str(), choices, 0);
}

void fillStackView(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  fillView(reader, object, builder);

  std::vector<resources::Object *> arranged;
  for (const document::Node *list : reader.getNode().getChildren())
    if (list->getName() == "subviews")
      for (const document::Node *child : list->getChildren())
        if (resources::Object *view = builder.findObject(*child))
          arranged.push_back(view);
  if (!arranged.empty()) {
    resources::Object *list = builder.getGraph().list("NSArray");
    for (resources::Object *view : arranged)
      list->append(view);
    object.setObject("UIStackViewArrangedSubviews", list);
  }
  object.setInteger("UIStackViewAxis", readStackChoice(reader, "axis"));
  object.setInteger("UIStackViewDistribution",
                    readStackChoice(reader, "distribution"));
  object.setInteger("UIStackViewAlignment",
                    readStackChoice(reader, "alignment"));
  double spacing = 0;
  readSpacing(reader, spacing);
  object.setNumber("UIStackViewSpacing", spacing);
  object.setBoolean("UIStackViewBaselineRelative",
                    reader.yes("baselineRelativeArrangement"));

  // With margins of its own, it arranges its views inside of them. The
  // directional ones are those of any view.
  const bool directional = reader.child("directionalEdgeInsets",
                                        "directionalLayoutMargins") != nullptr;
  const bool absolute =
      reader.child("edgeInsets", "layoutMargins") != nullptr;
  object.setBoolean("UIStackViewLayoutMarginsRelative",
                    directional || absolute);
  if (!directional && !absolute)
    object.setData("UIViewLayoutMargins", packDoubles({0, 0, 0, 0}));
  if (directional && absolute)
    reader.refuseElement("with two kinds of layout margins is not supported");
}

} // namespace uikit
