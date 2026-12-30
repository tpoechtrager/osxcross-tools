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

#include "harness/nib-text.h"

#include <cstdio>

#include "common/base/util/text.h"
#include "common/formats/resources/nib-archive.h"

namespace harness {

using resources::NibArchive;

namespace {

std::string formatNumber(double number) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.17g", number);
  return text;
}

} // unnamed namespace

bool writeText(const util::Bytes &data, std::string &text) {
  NibArchive archive;
  std::string error;
  if (!resources::parseNibArchive(data, archive, error))
    return false;

  static const char *const Types[] = {"int8",  "int16",  "int32", "int64",
                                      "false", "true",   "float", "double",
                                      "data",  "nil",    "object"};
  text = archive.trailer.empty() ? "" : "trailer\n";
  for (size_t i = 0; i < archive.objects.size(); ++i) {
    const NibArchive::Object &object = archive.objects[i];
    const NibArchive::Class &entry = archive.classes[object.classIndex];
    text += std::to_string(i) + " " + entry.name;
    for (const uint32_t fallback : entry.fallbacks)
      text += " " + archive.classes[fallback].name;
    text += "\n";

    for (const NibArchive::Value &value : object.values) {
      text += "  " + archive.keys[value.key] + " " + Types[value.type];
      if (value.type <= NibArchive::INT64 || value.type == NibArchive::OBJECT)
        text += " " + std::to_string(value.integer);
      else if (value.type == NibArchive::FLOAT ||
               value.type == NibArchive::DOUBLE)
        text += " " + formatNumber(value.number);
      else if (value.type == NibArchive::DATA)
        text += " \"" + util::escape(util::toString(value.data)) + "\"";
      text += "\n";
    }
  }
  return true;
}

} // namespace harness
