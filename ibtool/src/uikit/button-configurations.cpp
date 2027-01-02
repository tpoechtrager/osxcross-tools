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

// What Apple's ibtool writes for a button with a configuration from iOS 15.0
// on. It is the same for 15.0, 17.0 and 26.0. Below 15.0 the button has its
// states beside the configuration, which is not supported.

#include "uikit/button-configurations.h"

#include <cstdint>
#include <string>

#include "nib/localized-text.h"
#include "uikit/colors.h"
#include "uikit/fonts.h"
#include "uikit/image-views.h"
#include "uikit/symbol-images.h"

namespace uikit {

namespace {

enum Style { PLAIN = 0, GRAY = 1, TINTED = 2, FILLED = 3 };

const document::Choice Styles[] = {{"plain", PLAIN},
                                   {"gray", GRAY},
                                   {"tinted", TINTED},
                                   {"filled", FILLED},
                                   {nullptr, 0}};

const document::Choice CornerStyles[] = {
    {"dynamic", 0}, {"fixed", -1}, {"small", 1},  {"medium", 2},
    {"large", 3},   {"capsule", 4}, {nullptr, 0}};

enum Size { MEDIUM = 0, SMALL = 1, MINI = 2, LARGE = 3 };

const document::Choice Sizes[] = {{"medium", MEDIUM},
                                  {"small", SMALL},
                                  {"mini", MINI},
                                  {"large", LARGE},
                                  {nullptr, 0}};

const document::Choice Alignments[] = {{"automatic", 0},
                                       {"leading", 1},
                                       {"center", 2},
                                       {"trailing", 3},
                                       {nullptr, 0}};

const document::Choice Placements[] = {{"top", 1},
                                       {"leading", 2},
                                       {"bottom", 4},
                                       {"trailing", 8},
                                       {nullptr, 0}};

const document::Choice MacIdioms[] = {{"automatic", 0},
                                      {"bordered", 1},
                                      {"borderless", 2},
                                      {"borderlessTinted", 3},
                                      {nullptr, 0}};

const char *const States[] = {"normal", "highlighted", "disabled", "selected",
                              "focused"};

// The image of the configuration or of its background. A symbol configuration
// of the image itself, which makes Apple's ibtool write more, was not measured
// here.
resources::Object *makeImageAlone(document::Reader &reader,
                                  nib::Builder &builder) {
  const StateImage image = makeStateImage(reader, builder);
  if (image.configuration)
    reader.refuseElement("has a symbol configuration that is not supported");
  return image.image;
}

// The states and the font of the button change nothing. What they have is
// checked like in any button.
void readStates(document::Reader &button, nib::Builder &builder) {
  for (const char *key : States) {
    const document::Node *node = button.child("state", key);
    if (!node)
      continue;
    document::Reader state(*node, builder.getPass().problems);
    state.string("title", "");
    makeImageAlone(state, builder);
    if (state.has("backgroundImage"))
      makeImage(state, "backgroundImage", builder);
    for (const char *color : {"titleColor", "titleShadowColor"})
      if (const document::Node *child = state.child("color", color))
        makeForegroundColor(*child, builder);
  }
  // Not written.
  makeFont(button, "fontDescription", 15, builder);
}

// The corners of the background: Apple's ibtool does not round those of a
// dynamic style by the style.
double getCornerRadius(int64_t size, int64_t cornerStyle) {
  if (size == SMALL || size == MINI)
    return 14;
  const double radius = size == LARGE ? 25 : 17;
  return cornerStyle ? radius * 0.35 : radius;
}

// The color behind a button of this style without a baseBackgroundColor.
resources::Object *makeStyleColor(int64_t style, nib::Builder &builder) {
  switch (style) {
  case GRAY:
    return makeOwnColor(120 / 255.0, 120 / 255.0, 128 / 255.0, 0.16,
                        builder);
  case TINTED:
    return makeOwnColor(0, 136 / 255.0, 1, 0.18, builder);
  case FILLED:
    return makeOwnColor(0, 136 / 255.0, 1, 1, builder);
  default:
    return makeGrayColor("clearColor", 0, 0, builder);
  }
}

// The NSAttributes of a title: its font, if the document names one. Equal ones
// of a NIB are one object.
resources::Object *makeAttributes(resources::Object *font,
                                  nib::Builder &builder) {
  resources::Object *&attributes = builder.getNamed(
      "title attributes " +
      std::to_string(reinterpret_cast<std::uintptr_t>(font)));
  if (attributes)
    return attributes;
  resources::Graph &graph = builder.getGraph();
  attributes = graph.dictionary("NSDictionary");
  if (font)
    attributes->append(graph.text("NSString", "NSFont"), font);
  return attributes;
}

// The title or subtitle: 'key' names it, 'fontKey' its font.
resources::Object *makeTitle(document::Reader &configuration,
                             const char *key, const char *fontKey,
                             const document::Node &button,
                             nib::Builder &builder) {
  resources::Object *font = nullptr;
  if (configuration.getNode().getChildren().size() &&
      document::findChild(configuration.getNode(), "fontDescription",
                          fontKey))
    font = makeFont(configuration, fontKey, 15, builder).object;
  const std::string text = configuration.string(key, "");
  resources::Graph &graph = builder.getGraph();
  resources::Object *title =
      graph.make("NSAttributedString", "NSAttributedString");
  title->setObject("NSString",
                   nib::makeLocalizedText(builder, button,
                                          std::string("configuration.") + key,
                                          text));
  if (!text.empty())
    title->setObject("NSAttributes", makeAttributes(font, builder));
  return title;
}

// A base color of the configuration, or null.
resources::Object *makeBaseColor(const document::Node *color,
                                 nib::Builder &builder) {
  return color ? makeForegroundColor(*color, builder) : nullptr;
}

resources::Object *makeBackground(document::Reader &configuration,
                                  int64_t style, double radius,
                                  const document::Node *baseColor,
                                  const document::Node *tint,
                                  nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  resources::Object *image = nullptr;
  if (const document::Node *node =
          configuration.child("backgroundConfiguration", "background")) {
    document::Reader background(*node, problems);
    image = makeImageAlone(background, builder);
  }

  resources::Graph &graph = builder.getGraph();
  resources::Object *result =
      graph.make("UIBackgroundConfiguration", "UIBackgroundConfiguration");
  const auto setCustomized = [&](const char *key, bool customized) {
    result->setBoolean(std::string("hasCustomized-") + key, customized);
  };
  result->setObject("customView", nullptr);
  setCustomized("customView", false);
  result->setNumber("cornerRadius", radius);
  setCustomized("cornerRadius", false);
  result->setInteger("maskedCorners", 15);
  setCustomized("maskedCorners", false);
  // A tint color of the button wins over the style and over a
  // baseBackgroundColor.
  result->setObject("backgroundColor",
                    tint        ? copyColorValues(*tint, builder, 0.18)
                    : baseColor ? copyColorValues(*baseColor, builder)
                                : makeStyleColor(style, builder));
  setCustomized("backgroundColor", false);
  result->setInteger("backgroundColorTransformerIdentifier", 0);
  setCustomized("backgroundColorTransformerIdentifier", false);
  result->setObject("visualEffect", nullptr);
  setCustomized("visualEffect", false);
  result->setObject("visualEffectGroupName", nullptr);
  setCustomized("visualEffectGroupName", false);
  result->setInteger("visualEffectblurClippingMode", 0);
  result->setObject("image", image);
  setCustomized("image", image != nullptr);
  result->setInteger("imageContentMode", 0);
  setCustomized("imageContentMode", false);
  result->setObject("backgroundInsets",
                    graph.text("NSString", "{0, 0, 0, 0}"));
  setCustomized("backgroundInsets", false);
  result->setInteger("edgesAddingLayoutMarginsToBackgroundInsets", 0);
  setCustomized("edgesAddingLayoutMarginsToBackgroundInsets", false);
  result->setObject("strokeColor",
                    makeGrayColor("clearColor", 0, 0, builder));
  setCustomized("strokeColor", true);
  result->setInteger("strokeColorTransformerIdentifier", 0);
  setCustomized("strokeColorTransformerIdentifier", false);
  result->setNumber("strokeWidth", 1);
  setCustomized("strokeWidth", true);
  result->setNumber("strokeOutset", 0);
  setCustomized("strokeOutset", false);
  result->setInteger("strokeLocation", 0);
  result->setInteger("defaultStyle", 0);
  result->setInteger("defaultStyle_v2", 0);
  return result;
}

} // unnamed namespace

resources::Object *makeButtonConfiguration(document::Reader &button,
                                           const document::Node &node,
                                           nib::Builder &builder) {
  const nib::Pass &pass = builder.getPass();
  document::Reader reader(node, pass.problems);
  readStates(button, builder);
  if (pass.target.deployment < target::Version(15, 0)) {
    reader.refuseElement("is only supported from iOS 15.0 on");
    reader.skip();
    return nullptr;
  }
  // The tint color of the button itself, not one that it inherits, from a
  // storyboard or a view around it.
  const document::Node *tint = button.child("color", "tintColor");
  if (tint && isInheritedTint(*tint))
    tint = nullptr;
  if (!reader.has("style"))
    reader.refuseElement("without a style is not supported");

  const int64_t style = reader.choice("style", Styles, PLAIN);
  const int64_t cornerStyle = reader.choice("cornerStyle", CornerStyles, 0);
  const int64_t size = reader.choice("buttonSize", Sizes, MEDIUM);
  const document::Node *background =
      reader.child("color", "baseBackgroundColor");
  const document::Node *foreground =
      reader.child("color", "baseForegroundColor");

  resources::Graph &graph = builder.getGraph();
  resources::Object *result =
      graph.make("UIButtonConfiguration", "UIButtonConfiguration");
  result->setInteger("UIButtonConfigurationButtonStyle", style);
  result->setObject("UIButtonConfigurationBackground",
                    makeBackground(reader, style,
                                   getCornerRadius(size, cornerStyle),
                                   background, tint, builder));
  result->setInteger("UIButtonConfigurationCornerStyle", cornerStyle);
  result->setInteger("UIButtonConfigurationButtonSize", size);
  result->setInteger("UIButtonConfigurationMacIdiomStyle",
                     reader.choice("macIdiomStyle", MacIdioms, 0));
  result->setObject("UIButtonConfigurationBaseBackgroundColor",
                    makeBaseColor(background, builder));
  result->setObject("UIButtonConfigurationBaseForegroundColor",
                    makeBaseColor(foreground, builder));

  resources::Object *image = makeImageAlone(reader, builder);
  result->setObject("UIButtonConfigurationImage", image);
  resources::Object *symbols = nullptr;
  const char *const configurationKey = "preferredSymbolConfigurationForImage";
  if (const document::Node *preferred =
          reader.child("preferredSymbolConfiguration", configurationKey)) {
    // Only a scale was measured.
    if (!image || document::findValue(*preferred, "configurationType"))
      reader.refuseElement("has a symbol configuration that is not supported");
    symbols = makeImageConfiguration(*preferred, builder);
  }
  result->setObject("UIButtonConfigurationPreferredSymbolConfigurationForImage",
                    symbols);
  result->setObject("UIButtonConfigurationSymbolContentTransition", nullptr);
  result->setBoolean("UIButtonConfigurationShowsActivityIndicator",
                     reader.yes("showsActivityIndicator"));
  result->setObject("UIButtonConfigurationTitle",
                    makeTitle(reader, "title", "titleFontDescription",
                              button.getNode(), builder));
  result->setObject("UIButtonConfigurationSubtitle",
                    makeTitle(reader, "subtitle", "subtitleFontDescription",
                              button.getNode(), builder));
  result->setInteger("UIButtonConfigurationImagePlacement",
                     reader.choice("imagePlacement", Placements, 2));
  result->setNumber("UIButtonConfigurationImagePadding",
                    reader.number("imagePadding", 0));
  result->setNumber("UIButtonConfigurationTitlePadding",
                    reader.number("titlePadding", 1));
  result->setInteger("UIButtonConfigurationTitleAlignment",
                     reader.choice("titleAlignment", Alignments, 0));
  return result;
}

} // namespace uikit
