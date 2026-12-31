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

#include "nib/custom-class.h"

#include "common/base/util/text.h"
#include "target/class-names.h"

namespace nib {

namespace {

resources::Object *makeText(Builder &builder, const std::string &text) {
  return builder.getGraph().text("NSString", text);
}

target::CustomClass getName(Builder &builder,
                            const ClassAttributes &attributes) {
  return target::getCustomClass(attributes.name, attributes.module,
                                attributes.targetProvider,
                                builder.getPass().target);
}

} // unnamed namespace

ClassAttributes readClass(document::Reader &reader) {
  ClassAttributes result;
  result.name = reader.text("customClass", "");
  result.hasModule = reader.has("customModule") ||
                     reader.has("customModuleProvider");
  result.module = reader.text("customModule", "");
  const document::Choice providers[] = {{"target", 1}, {nullptr, 0}};
  result.targetProvider =
      reader.choice("customModuleProvider", providers, 0) != 0;
  return result;
}

void checkCustomClass(document::Reader &reader,
                      const ClassAttributes &attributes,
                      const char *allowed) {
  if (attributes.name.empty()) {
    if (reader.has("customClass"))
      reader.refuse("customClass");
    else if (attributes.hasModule)
      reader.refuseElement("with a module needs a custom class");
  } else if (util::startsWith(attributes.name, "NS") &&
             (!allowed || attributes.name != allowed)) {
    reader.refuseElement("with the class \"" + attributes.name +
                         "\" is not supported");
  }
}

resources::Object *makeClassReference(Builder &builder,
                                      const ClassAttributes &attributes) {
  const target::CustomClass name = getName(builder, attributes);
  resources::Object *reference =
      builder.getGraph().make("IBClassReference", "IBClassReference");
  reference->setObject("IBClassName", makeText(builder, name.plain));
  reference->setObject("IBModuleName", name.module.empty()
                                           ? nullptr
                                           : makeText(builder, name.module));
  reference->setObject("IBModuleProvider",
                       name.targetProvider ? makeText(builder, "target")
                                           : nullptr);
  return reference;
}

resources::Object *makeSwapper(document::Reader &reader, Builder &builder,
                               const ClassAttributes &attributes,
                               const char *original) {
  checkCustomClass(reader, attributes, nullptr);
  resources::Object *object =
      builder.getGraph().make("NSClassSwapper", original);
  object->setObject("NSClassName",
                    makeText(builder, attributes.name.empty()
                                          ? std::string(original)
                                          : getName(builder, attributes).name));
  object->setObject("NSOriginalClassName", makeText(builder, original));
  return object;
}

resources::Object *makeSwappable(document::Reader &reader,
                                 const Element &element, Builder &builder) {
  if (reader.has("customClass") || reader.has("customModule") ||
      reader.has("customModuleProvider"))
    return makeSwapper(reader, builder, readClass(reader), element.className);
  return builder.getGraph().make(element.className, element.className);
}

} // namespace nib
