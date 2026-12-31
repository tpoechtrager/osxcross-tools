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

#include "uikit/visual-effects.h"

#include <string>

#include "uikit/colors.h"
#include "uikit/views.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

// UIBlurEffect's numbers of a style; -1 where the key is not written.
struct BlurStyle {
  const char *name;
  int64_t style, automatic, material;
};

const BlurStyle BlurStyles[] = {
    {"extraLight", 0, -1, -1},
    {"light", 1, -1, -1},
    {"dark", 2, -1, -1},
    {"regular", 1, 4, -1},
    {"prominent", 0, 5, -1},
    {"systemUltraThinMaterial", 1, 4, 6},
    {"systemThinMaterial", 1, 4, 7},
    {"systemMaterial", 1, 4, 8},
    {"systemThickMaterial", 1, 4, 9},
    {"systemChromeMaterial", 0, 5, 10},
    {"systemUltraThinMaterialLight", 1, -1, 11},
    {"systemThinMaterialLight", 1, -1, 12},
    {"systemMaterialLight", 1, -1, 13},
    {"systemThickMaterialLight", 1, -1, 14},
    {"systemChromeMaterialLight", 0, -1, 15},
    {"systemUltraThinMaterialDark", 2, -1, 16},
    {"systemThinMaterialDark", 2, -1, 17},
    {"systemMaterialDark", 2, -1, 18},
    {"systemThickMaterialDark", 2, -1, 19},
    {"systemChromeMaterialDark", 2, -1, 20}};

const document::Choice VibrancyStyles[] = {{"label", 0},
                                           {"secondaryLabel", 1},
                                           {"tertiaryLabel", 2},
                                           {"quaternaryLabel", 3},
                                           {"fill", 4},
                                           {"secondaryFill", 5},
                                           {"tertiaryFill", 6},
                                           {"separator", 7},
                                           {nullptr, 0}};

const BlurStyle *readBlurStyle(const document::Node &node,
                               nib::Builder &builder) {
  document::Reader blur(node, builder.getPass().problems);
  const std::string name = blur.text("style", "");
  for (const BlurStyle &style : BlurStyles)
    if (name == style.name)
      return &style;
  blur.refuse("style");
  return nullptr;
}

// 'prefix' is what a vibrancy effect puts before the keys of its blur.
void setBlur(resources::Object &effect, const BlurStyle &blur,
             const std::string &prefix) {
  if (blur.material >= 0)
    effect.setInteger(prefix + "MaterialStyle", blur.material);
  if (blur.automatic >= 0)
    effect.setInteger(prefix + "AutomaticStyle", blur.automatic);
  effect.setInteger(prefix + "Style", blur.style);
}

// The effect, and for a vibrancy effect the tint color that it gives the
// content view.
resources::Object *makeEffect(document::Reader &reader,
                              resources::Object *&tint,
                              nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const document::Node *plain = reader.child("blurEffect", "");
  const document::Node *vibrancy = reader.child("vibrancyEffect", "");
  if ((plain != nullptr) == (vibrancy != nullptr)) {
    reader.refuseElement("without exactly one effect is not supported");
    return nullptr;
  }
  if (plain) {
    const BlurStyle *blur = readBlurStyle(*plain, builder);
    if (!blur)
      return nullptr;
    resources::Object *effect = graph.make("UIBlurEffect", "UIBlurEffect");
    setBlur(*effect, *blur, "UIBlurEffect");
    return effect;
  }

  document::Reader values(*vibrancy, builder.getPass().problems);
  const document::Node *inner = values.child("blurEffect", "");
  if (!inner) {
    values.refuseElement("without a blur effect is not supported");
    return nullptr;
  }
  const BlurStyle *blur = readBlurStyle(*inner, builder);
  // Without the attribute it is that of secondary labels.
  const int64_t style = values.choice("style", VibrancyStyles, 1);
  if (!blur)
    return nullptr;
  resources::Object *effect =
      graph.make("UIVibrancyEffect", "UIVibrancyEffect");
  // Only a material has styles of vibrancy. The one of labels makes the
  // content almost black or white, everything else white.
  const bool material = blur->material >= 0;
  if (material)
    effect->setInteger("UIVibrancyEffectVibrancyStyle", style);
  setBlur(*effect, *blur, "UIVibrancyEffectBlur");
  if (material && style == 0)
    tint = makeGrayColor("", blur->style == 2 ? 1 : 0, 0.96, builder);
  else
    tint = makeGrayColor("whiteColor", 1, 1, builder);
  return effect;
}

// The name of the tint color that a vibrancy effect gives its content view.
std::string getTintName(const document::Node &effectView) {
  return "effectTint " + effectView.getID();
}

} // unnamed namespace

bool isEffectContent(const document::Node &node) {
  return node.getKey() == "contentView" && node.getParent() &&
         node.getParent()->getName() == "visualEffectView";
}

resources::Object *getEffectTint(const document::Node &content,
                                 nib::Builder &builder) {
  return builder.getNamed(getTintName(*content.getParent()));
}

resources::Object *makeEffectContentView(nib::Builder &builder) {
  // A custom class of it was not measured, so that it is not read.
  return builder.getGraph().make("_UIVisualEffectContentView",
                                 "_UIVisualEffectContentView");
}

void fillVisualEffectView(document::Reader &reader, resources::Object &object,
                          nib::Builder &builder) {
  if (!reader.requireID() ||
      !setViewValues(reader, object, builder, Usual()))
    return;
  object.setBoolean("UIShouldNotAdaptToMaterials", true);

  resources::Object *tint = nullptr;
  resources::Object *effect = makeEffect(reader, tint, builder);
  // The views inside ask for it while they are compiled.
  builder.getNamed(getTintName(reader.getNode())) = tint;
  const document::Node *content = reader.child("view", "contentView");
  resources::Object *view = content ? builder.compile(*content) : nullptr;
  if (!view) {
    reader.refuseElement("without a content view is not supported");
    return;
  }
  view->setBoolean("UIShouldNotAdaptToMaterials", true);
  if (tint) {
    // Apple's ibtool drops a tint color of the content view here.
    for (const document::Node *child : content->getChildren())
      if (child->getName() == "color" && child->getKey() == "tintColor")
        document::Reader(*child, builder.getPass().problems)
            .refuseElement("is not supported for this view");
    view->setObject("UITintColor", tint);
  }
  // The walk takes the subviews of the content view right after it, as it does
  // those of the content view of a cell.
  Note &note = getNote(reader.getNode(), builder);
  note.references.push_back(view);
  for (const document::Node *list : content->getChildren())
    if (list->getName() == "subviews")
      for (const document::Node *subview : list->getChildren())
        if (resources::Object *child = builder.findObject(*subview))
          note.references.push_back(child);
  object.setObject("UIVisualEffectViewEffect", effect);
  object.setObject("UIVisualEffectViewGroupName", nullptr);
  object.setObject("UIVisualEffectViewContentView", view);
  setOwnConstraints(reader.getNode(), object, builder);
}

} // namespace uikit
