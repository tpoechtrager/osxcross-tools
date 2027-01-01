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

// NSMenu and NSMenuItem.

#include "appkit/elements.h"

#include <string>

#include "appkit/images.h"
#include "nib/localized-text.h"
#include "nib/properties.h"

namespace appkit {

namespace {

// The bits of NSEventModifierFlags.
const int64_t CommandMask = 1 << 20;

struct Modifier {
  const char *attribute;
  int64_t mask;
};

const Modifier Modifiers[] = {{"shift", 1 << 17},
                              {"control", 1 << 18},
                              {"option", 1 << 19},
                              {"command", CommandMask}};

const char *const SystemMenus[][2] = {
    {"main", "_NSMainMenu"},           {"apple", "_NSAppleMenu"},
    {"services", "_NSServicesMenu"},   {"window", "_NSWindowsMenu"},
    {"help", "_NSHelpMenu"},           {"font", "_NSFontMenu"},
    {"recentDocuments", "_NSRecentDocumentsMenu"},
};

// The image of the state of a menu item, one of each in a NIB.
resources::Object *getStateImage(nib::Builder &builder,
                                 const std::string &name,
                                 const std::string &size) {
  resources::Object *&image = builder.getNamed(name);
  if (image)
    return image;

  resources::Graph &graph = builder.getGraph();
  resources::Object *value = graph.make("NSValue", "NSValue");
  value->setInteger("NS.special", 2); // a size
  value->setObject("NS.sizeval", graph.text("NSString", size));
  image = graph.make("NSCustomResource", "NSCustomResource");
  image->setObject("NSClassName", graph.text("NSString", "NSImage"));
  image->setObject("NSResourceName", graph.text("NSString", name));
  image->setObject("IBNamespaceID", nullptr);
  image->setObject("IBDesignSize", value);
  image->setObject("IBDesignImageConfiguration", nullptr);
  return image;
}

// The modifiers of the key equivalent. Without a <modifierMask>, it is the
// command key, and none for a separator.
int64_t readModifiers(document::Reader &reader, bool separator,
                      nib::Builder &builder) {
  const document::Node *node =
      reader.child("modifierMask", "keyEquivalentModifierMask");
  if (!node)
    return separator ? 0 : CommandMask;

  document::Reader mask(*node, builder.getPass().problems);
  int64_t result = 0;
  for (const Modifier &modifier : Modifiers)
    if (mask.yes(modifier.attribute))
      result |= modifier.mask;
  return result;
}

} // unnamed namespace

std::string readItemTitle(document::Reader &reader) {
  return reader.string("title", "");
}

void fillMenu(document::Reader &reader, resources::Object &object,
              nib::Builder &builder) {
  const nib::Property properties[] = {
      {"title", nib::Property::LOCALIZED_TEXT, "NSTitle"}};
  nib::applyProperties(reader, properties, 1, object, builder);
  if (!reader.flag("autoenablesItems", true))
    object.setBoolean("NSNoAutoenable", true);

  resources::Object *list = builder.getGraph().list("NSMutableArray");
  object.setObject("NSMenuItems", list);
  if (const document::Node *items = reader.child("items", "")) {
    document::Reader itemsReader(*items, builder.getPass().problems);
    for (const document::Node *child : items->getChildren()) {
      if (child->getName() != "menuItem")
        continue;
      builder.setParent(*child, &object);
      if (resources::Object *item = builder.compile(*child))
        list->append(item);
    }
  }

  if (!reader.has("systemMenu"))
    return;
  const std::string system = reader.text("systemMenu", "");
  for (const auto &menu : SystemMenus) {
    if (system == menu[0]) {
      object.setObject("NSName",
                       builder.getGraph().text("NSString", menu[1]));
      return;
    }
  }
  reader.refuse("systemMenu");
}

void fillMenuItem(document::Reader &reader, resources::Object &object,
                  nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const document::Node &node = reader.getNode();
  const document::Node *items = node.getParent();
  const document::Node *list = items ? items->getParent() : nullptr;
  if (list)
    if (resources::Object *menu = builder.getObject(*list))
      object.setObject("NSMenu", menu);
  const MenuNote *note =
      list ? static_cast<const MenuNote *>(builder.findNote(*list)) : nullptr;

  const bool separator = reader.yes("isSeparatorItem");
  const std::string title = readItemTitle(reader);
  if (separator && !title.empty())
    reader.refuseElement("that is a separator cannot have a title");
  if (separator)
    for (const char *attribute : {"keyEquivalent", "enabled", "alternate",
                                  "state", "image", "indentationLevel"})
      if (reader.has(attribute)) {
        reader.text(attribute, "");
        reader.refuseElement("that is a separator cannot have \"" +
                             std::string(attribute) + "\"");
      }

  bool disabled = separator || (note && note->disabled);
  if (!separator && reader.has("enabled")) {
    if (reader.text("enabled", "") != "NO")
      reader.refuse("enabled");
    disabled = true;
  }
  if (disabled)
    object.setBoolean("NSIsDisabled", true);
  if (separator)
    object.setBoolean("NSIsSeparator", true);

  object.setObject("NSTitle", nib::makeLocalizedText(builder, node, "title",
                                                     title));
  const nib::Property properties[] = {
      {"alternate", nib::Property::FLAG, "NSIsAlternate"},
      {"identifier", nib::Property::TEXT, "NSMenuItemIdentifier"},
  };
  nib::applyProperties(reader, properties,
                       sizeof(properties) / sizeof(*properties), object,
                       builder);

  object.setBoolean("NSAllowsKeyEquivalentLocalization", true);
  object.setBoolean("NSAllowsKeyEquivalentMirroring", true);
  object.setObject("NSKeyEquiv",
                   graph.text("NSString", reader.string("keyEquivalent", "")));
  if (const int64_t modifiers = readModifiers(reader, separator, builder))
    object.setInteger("NSKeyEquivModMask", modifiers);
  object.setInteger("NSMnemonicLoc", 0x7fffffff);
  const document::Choice states[] = {
      {"off", 0}, {"on", 1}, {"mixed", -1}, {nullptr, 0}};
  int64_t state = reader.choice("state", states, 0);
  bool hidden = reader.flag("hidden", false);
  if (note) {
    const auto at = note->items.find(&node);
    if (at != note->items.end()) {
      state = at->second.state;
      hidden = at->second.hidden;
    }
  }
  if (state)
    object.setInteger("NSState", state);
  if (hidden)
    object.setBoolean("NSIsHidden", true);
  if (reader.has("image")) {
    // A symbol of the system, as on a button.
    const bool symbol = reader.has("catalog");
    if (symbol)
      reader.expect("catalog", "system");
    object.setObject("NSImage", makeImage(reader, reader.text("image", ""),
                                          builder, symbol));
  }
  object.setObject("NSOnImage",
                   getStateImage(builder, "NSMenuCheckmark", "{18, 16}"));
  object.setObject("NSMixedImage",
                   getStateImage(builder, "NSMenuMixedState", "{18, 4}"));
  // The items of a pop-up button choose themselves, except those with a
  // submenu.
  if (note && note->popUpCell && !reader.child("menu", "submenu")) {
    object.setObject("NSAction",
                     graph.text("NSString", "_popUpItemAction:"));
    object.setObject("NSTarget", note->popUpCell);
  }
  object.setBoolean("NSHiddenInRepresentation", false);

  // Like Apple's ibtool, only a tag other than 0.
  if (const int64_t tag = reader.integer("tag", 0))
    object.setInteger("NSTag", tag);
  // Apple's ibtool makes 15 of more and does not open a negative one.
  const int64_t level = reader.integer("indentationLevel", 0);
  if (level < 0 || level > 15)
    reader.refuse("indentationLevel");
  else if (level)
    object.setInteger("NSIndent", level);
  // Only an empty title with attributes is known.
  if (const document::Node *title =
          reader.child("attributedString", "attributedTitle")) {
    document::Reader attributed(*title, builder.getPass().problems);
    if (!title->getChildren().empty())
      attributed.refuseElement("of a menu item is only supported empty");
    resources::Object *string =
        graph.make("NSAttributedString", "NSAttributedString");
    string->setObject("NSString", graph.text("NSString", ""));
    object.setObject("NSAttributedTitle", string);
  }

  const document::Node *submenu = reader.child("menu", "submenu");
  if (!submenu)
    return;
  // Below macOS 15.0 the items of the submenu of a separator are disabled.
  // Those below a pop-up button choose themselves, too.
  if (separator && note && note->popUpCell && builder.getPass().head.storyboard)
    reader.refuseElement("that is a separator with a submenu is not supported "
                         "in a pop-up button of a storyboard");
  if (separator || (note && note->popUpCell)) {
    MenuNote *below = new MenuNote;
    // From macOS 15.0 on, Apple's ibtool leaves them enabled.
    below->disabled =
        separator &&
        builder.getPass().target.deployment < target::Version(15, 0);
    below->popUpCell = note ? note->popUpCell : nullptr;
    builder.setNote(*submenu, std::unique_ptr<nib::Note>(below));
  }
  // The action of such an item opens the submenu.
  if (reader.child("connections", ""))
    reader.refuseElement("with a submenu cannot have connections");
  builder.setParent(*submenu, &object);
  if (resources::Object *menu = builder.compile(*submenu)) {
    object.setObject("NSAction", graph.text("NSString", "submenuAction:"));
    object.setObject("NSTarget", menu);
    object.setObject("NSSubmenu", menu);
  }
  // Below macOS 15 a storyboard marks the items that have a submenu.
  if (builder.isOldStoryboard())
    object.setBoolean("NSAllowedForLimitedAppMode", true);
}

} // namespace appkit
