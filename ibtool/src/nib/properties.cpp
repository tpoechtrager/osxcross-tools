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

#include "nib/properties.h"

#include <string>

#include "nib/localized-text.h"

namespace nib {

void applyProperties(document::Reader &reader, const Property *properties,
                     size_t count, resources::Object &object,
                     Builder &builder) {
  for (size_t i = 0; i < count; ++i) {
    const Property &property = properties[i];
    const bool present = reader.has(property.attribute);
    const std::string value = reader.text(property.attribute, "");
    switch (property.form) {
    case Property::FLAG:
      if (present && value != "YES")
        reader.refuse(property.attribute);
      else if (present)
        object.setBoolean(property.key, true);
      break;
    case Property::TEXT:
      if (present && value.empty())
        reader.refuse(property.attribute);
      else if (present)
        object.setObject(property.key,
                         builder.getGraph().text("NSString", value));
      break;
    case Property::LOCALIZED_TEXT:
      object.setObject(property.key,
                       makeLocalizedText(builder, reader.getNode(),
                                         property.attribute, value));
      break;
    }
  }
}

} // namespace nib
