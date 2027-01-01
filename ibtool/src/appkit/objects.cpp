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

// The objects that are not views, windows or menus: the application, custom
// objects and the shared defaults controller.

#include "appkit/elements.h"

#include <string>

#include "common/base/util/text.h"
#include "nib/custom-class.h"
#include "target/class-names.h"

namespace appkit {

namespace {

resources::Object *makeText(nib::Builder &builder, const std::string &text) {
  return builder.getGraph().text("NSString", text);
}

// An NSCustomObject, whose IBClassReference has the names of the class. The
// name of the object itself is 'standIn' if that is not empty.
resources::Object *makeCustomObject(nib::Builder &builder,
                                    const nib::ClassAttributes &attributes,
                                    const char *standIn) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *object = graph.make("NSCustomObject", "NSCustomObject");
  // Below macOS 15.0, a plain NSObject has none, such as the File's Owner that
  // no class was set for. "Application" has one.
  if (*standIn || attributes.name != "NSObject" || attributes.hasModule ||
      builder.getViewTarget() >= target::Version(15, 0))
    object->setObject("IBClassReference",
                      nib::makeClassReference(builder, attributes));
  const target::CustomClass name = target::getCustomClass(
      attributes.name, attributes.module, attributes.targetProvider,
      builder.getPass().target);
  object->setObject("NSClassName",
                    makeText(builder, *standIn ? standIn : name.name));
  return object;
}

} // unnamed namespace

resources::Object *createApplication(document::Reader &reader,
                                     const nib::Element &element,
                                     nib::Builder &builder) {
  if (!builder.getPass().head.storyboard)
    reader.refuseElement("is only supported in storyboards");
  resources::Object *object = nib::makePlain(reader, element, builder);
  object->setObject("NSClassName", makeText(builder, "NSApplication"));
  // Where the editor shows it; no scene id goes into any archive.
  reader.text("sceneMemberID", "");
  return object;
}

void fillApplication(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder) {
  const document::Node *menu = reader.child("menu", "mainMenu");
  if (!menu) {
    reader.refuseElement("without a main menu is not supported");
    return;
  }
  object.setObject("IBMainMenu", builder.compile(*menu));
}

resources::Object *createCustomObject(document::Reader &reader,
                                      const nib::Element &,
                                      nib::Builder &builder) {
  const document::Head &head = builder.getPass().head;
  const std::string &id = reader.getNode().getID();
  const nib::ClassAttributes attributes = nib::readClass(reader);

  if (attributes.name.empty()) {
    reader.refuseElement("without a custom class is not supported");
    return nullptr;
  }

  // "Application" of a XIB.
  if (!head.storyboard && id == "-3") {
    if (attributes.name != "NSObject" || attributes.hasModule)
      reader.refuseElement("with the id -3 has to be a plain NSObject");
    return makeCustomObject(builder, attributes, "NSApplication");
  }

  // In storyboards and "direct" XIBs, objects other than the File's Owner are
  // created by the NIB itself and not by NSCustomObject, except for classes
  // of AppKit. How Apple's tool knows these is not measured; NSFontManager is
  // the only one.
  const bool swapped = head.direct && (head.storyboard || id != "-2");
  if (attributes.name == "NSFontManager") {
    if (attributes.hasModule)
      reader.refuseElement("of NSFontManager cannot have a module");
  } else if (swapped && util::startsWith(attributes.name, "NS")) {
    reader.refuseElement("with the class \"" + attributes.name +
                         "\" is not supported in this kind of document");
  } else if (swapped) {
    const target::CustomClass name = target::getCustomClass(
        attributes.name, attributes.module, attributes.targetProvider,
        builder.getPass().target);
    resources::Object *object =
        builder.getGraph().make("NSClassSwapper", "NSObject");
    object->setObject("NSClassName", makeText(builder, name.name));
    object->setObject("NSOriginalClassName", makeText(builder, "NSObject"));
    object->setBoolean("NSInitializeWithInit", true);
    return object;
  }
  return makeCustomObject(builder, attributes, "");
}

resources::Object *createUserDefaultsController(document::Reader &reader,
                                                const nib::Element &element,
                                                nib::Builder &builder) {
  if (builder.getPass().head.storyboard)
    reader.refuseElement("is only supported in XIBs");
  resources::Object *object = nib::makePlain(reader, element, builder);
  if (reader.flag("representsSharedInstance", false)) {
    object->setBoolean("NSSharedInstance", true);
    // The shared one has no NSAppliesImmediately; "YES" is not measured.
    if (reader.has("appliesImmediately") &&
        reader.flag("appliesImmediately", false))
      reader.refuse("appliesImmediately");
  } else if (reader.flag("appliesImmediately", true)) {
    object->setBoolean("NSAppliesImmediately", true);
  }
  if (const document::Node *list = reader.child("declaredKeys", "")) {
    document::Reader entry(*list, builder.getPass().problems);
    resources::Graph &graph = builder.getGraph();
    resources::Object *keys = graph.list("NSMutableArray");
    bool any = false;
    for (const document::Node *child : list->getChildren()) {
      if (child->getName() != "string")
        continue; // reported as unread
      document::Reader key(*child, builder.getPass().problems);
      const std::string text = key.content();
      if (text.empty())
        key.refuseElement("needs a text");
      keys->append(graph.text("NSString", text));
      any = true;
    }
    // Apple's ibtool leaves out an empty list.
    if (any)
      object->setObject("NSDeclaredKeys", keys);
  }
  return object;
}

} // namespace appkit
