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

// A flag that is only measured with the value YES.
bool readYes(document::Reader &reader, const char *attribute) {
  if (!reader.has(attribute))
    return false;
  if (reader.text(attribute, "") != "YES")
    reader.refuse(attribute);
  return true;
}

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

// The title is an attribute, or with line breaks or tabs a <string> element.
std::string readTitle(document::Reader &reader, nib::Builder &builder) {
  const document::Node *node = reader.child("string", "title");
  if (!node)
    return reader.text("title", "");
  document::Reader string(*node, builder.getPass().problems);
  if (reader.has("title"))
    reader.refuse("title");
  return string.content();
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
    if (readYes(mask, modifier.attribute))
      result |= modifier.mask;
  return result;
}

} // unnamed namespace

void fillMenu(document::Reader &reader, resources::Object &object,
              nib::Builder &builder) {
  const nib::Property properties[] = {
      {"title", nib::Property::LOCALIZED_TEXT, "NSTitle"}};
  nib::applyProperties(reader, properties, 1, object, builder);

  resources::Object *list = builder.getGraph().list("NSMutableArray");
  object.setObject("NSMenuItems", list);
  if (const document::Node *items = reader.child("items", "")) {
    document::Reader itemsReader(*items, builder.getPass().problems);
    for (const document::Node *child : items->getChildren()) {
      if (child->getName() != "menuItem")
        continue;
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

resources::Object *createMenuItem(document::Reader &reader,
                                  const nib::Element &element,
                                  nib::Builder &builder) {
  const document::Node *items = reader.getNode().getParent();
  if (!items || items->getName() != "items")
    reader.refuseElement("is only supported in a menu");
  return nib::makePlain(reader, element, builder);
}

void fillMenuItem(document::Reader &reader, resources::Object &object,
                  nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const document::Node &node = reader.getNode();
  const document::Node *items = node.getParent();
  if (items && items->getParent())
    if (resources::Object *menu = builder.getObject(*items->getParent()))
      object.setObject("NSMenu", menu);

  const bool separator = readYes(reader, "isSeparatorItem");
  const std::string title = readTitle(reader, builder);
  if (separator && !title.empty())
    reader.refuseElement("that is a separator cannot have a title");
  if (separator)
    for (const char *attribute : {"keyEquivalent", "enabled", "alternate"})
      if (reader.has(attribute)) {
        reader.text(attribute, "");
        reader.refuseElement("that is a separator cannot have \"" +
                             std::string(attribute) + "\"");
      }

  bool disabled = separator;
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
                   graph.text("NSString", reader.text("keyEquivalent", "")));
  if (const int64_t modifiers = readModifiers(reader, separator, builder))
    object.setInteger("NSKeyEquivModMask", modifiers);
  object.setInteger("NSMnemonicLoc", 0x7fffffff);
  object.setObject("NSOnImage",
                   getStateImage(builder, "NSMenuCheckmark", "{18, 16}"));
  object.setObject("NSMixedImage",
                   getStateImage(builder, "NSMenuMixedState", "{18, 4}"));
  object.setBoolean("NSHiddenInRepresentation", false);

  // A tag of 0 or less is not measured.
  if (reader.has("tag")) {
    const int64_t tag = reader.integer("tag", 0);
    if (tag <= 0)
      reader.refuse("tag");
    else
      object.setInteger("NSTag", tag);
  }

  const document::Node *submenu = reader.child("menu", "submenu");
  if (!submenu)
    return;
  if (separator)
    reader.refuseElement("that is a separator cannot have a submenu");
  // The action of such an item opens the submenu.
  if (reader.child("connections", ""))
    reader.refuseElement("with a submenu cannot have connections");
  if (resources::Object *menu = builder.compile(*submenu)) {
    object.setObject("NSAction", graph.text("NSString", "submenuAction:"));
    object.setObject("NSTarget", menu);
    object.setObject("NSSubmenu", menu);
  }
  // Below macOS 15 a storyboard marks the items that have a submenu.
  const nib::Pass &pass = builder.getPass();
  if (pass.head.storyboard &&
      pass.target.deployment < target::Version(15, 0))
    object.setBoolean("NSAllowedForLimitedAppMode", true);
}

} // namespace appkit
