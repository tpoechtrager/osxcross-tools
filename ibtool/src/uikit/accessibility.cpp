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

#include "uikit/accessibility.h"

#include <string>

#include "nib/localized-text.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

struct Trait {
  const char *name;
  int64_t bit;
};

const Trait Traits[] = {
    {"none", 0},
    {"button", 1},
    {"link", 2},
    {"image", 4},
    {"selected", 8},
    {"playsSound", 16},
    {"keyboardKey", 32},
    {"staticText", 64},
    {"summaryElement", 128},
    {"notEnabled", 256},
    {"updatesFrequently", 512},
    {"searchField", 1024},
    {"startsMediaSession", 2048},
    {"adjustable", 4096},
    {"allowsDirectInteraction", 8192},
    {"causesPageTurn", 16384},
    {"header", 65536},
};

resources::Object *makeConfiguration(document::Reader &reader,
                                     const document::Node &node,
                                     resources::Object &view,
                                     nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  document::Problems &problems = builder.getPass().problems;
  resources::Object *configuration =
      graph.make("UIRuntimeAccessibilityConfiguration",
                 "UIRuntimeAccessibilityConfiguration");
  // Apple's spelling.
  configuration->setObject("UIAccessibileObject", &view);

  // The hint and the label can be translated, the identifier cannot. Their
  // keys are those of the view.
  struct Text {
    const char *attribute, *key, *translation;
  };
  const Text texts[] = {
      {"hint", "UIAccessibilityHint", "accessibilityHint"},
      {"identifier", "UIAccessibilityIdentifier", nullptr},
      {"label", "UIAccessibilityLabel", "accessibilityLabel"}};
  for (const Text &entry : texts) {
    if (!reader.has(entry.attribute) &&
        !reader.child("string", entry.attribute))
      continue;
    const std::string text = reader.string(entry.attribute, "");
    configuration->setObject(
        entry.key,
        entry.translation
            ? nib::makeLocalizedText(builder, node, entry.translation, text)
            : graph.text("NSString", text));
  }

  if (const document::Node *node =
          reader.child("accessibilityTraits", "traits")) {
    document::Reader traits(*node, problems);
    int64_t bits = 0;
    for (const Trait &trait : Traits)
      if (traits.yes(trait.name))
        bits |= trait.bit;
    configuration->setObject("UIAccessibilityTraits", graph.integer(bits));
  }
  if (const document::Node *node = reader.child("bool", "isElement")) {
    document::Reader element(*node, problems);
    const std::string value = element.text("value", "");
    if (value != "YES" && value != "NO")
      element.refuse("value");
    configuration->setObject("UIIsAccessibilityElement",
                             graph.integer(value == "YES"));
  }
  return configuration;
}

} // unnamed namespace

resources::Object *makeAccessibility(nib::Builder &builder) {
  resources::Object *list = builder.getGraph().list("NSArray");
  for (const document::Node *node : builder.getNodes()) {
    const nib::Element *element = nib::findElement(
        builder.getPass().elements, builder.getPass().elementCount,
        node->getName());
    if (!element || !(element->roles & nib::IsView) ||
        isUnlisted(*node, builder))
      continue;
    const document::Node *child =
        document::Reader(*node, builder.getPass().problems)
            .child("accessibility", "accessibilityConfiguration");
    if (!child)
      continue;
    document::Reader reader(*child, builder.getPass().problems);
    list->append(makeConfiguration(reader, *node, *builder.getObject(*node),
                                   builder));
  }
  return list;
}

} // namespace uikit
