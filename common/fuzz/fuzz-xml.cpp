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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

// libFuzzer target for xml/element (see fuzz.cpp for the others). Every input
// goes through the settings of the two tree readers: the limits of the table of
// contents of XAR archives (64 levels, a low number of elements, a DOCTYPE only
// before the root element, its subset skipped) and those of the Xcode files
// (256 levels, no limit, a DOCTYPE anywhere, no subset). The reader of property
// lists (base/plist/plist.h) has a target of its own. Errors in the input are
// fine; crashes, hangs and sanitizer reports are not.

#include <cstddef>
#include <cstdint>
#include <string>

#include "common/base/xml/element.h"

namespace {

size_t countNodes(const xml::Element &node) {
  size_t count = 1;

  for (const xml::Element &child : node.children)
    count += countNodes(child);

  return count;
}

void read(const char *data, size_t size, const xml::Settings &settings) {
  xml::Element root;
  xml::Error error;

  if (xml::parse(data, size, settings, root, error)) {
    if (settings.maxElements != 0 && countNodes(root) > settings.maxElements)
      __builtin_trap();

    // The accessors on what was read.
    root.trimmedText();
    std::string value;

    if (!root.attributes.empty() &&
        !root.attribute(root.attributes[0].first, value))
      __builtin_trap();

    if (!root.children.empty()) {
      if (root.findChild(root.children[0].name) == nullptr ||
          root.findChildren(root.children[0].name).empty())
        __builtin_trap();
    }
  } else if (error.code == xml::Error::NONE || error.offset > size ||
             error.start > size) {
    __builtin_trap();
  }
}

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  const char *text = reinterpret_cast<const char *>(data);

  xml::Settings archive;
  // A low limit of elements, so that the limit is reached.
  archive.maxElements = 1 + (size & 0xff);
  read(text, size, archive);

  xml::Settings files;
  files.maxDepth = 256;
  files.internalSubset = xml::Settings::REFUSE;
  files.doctype = xml::Settings::ANYWHERE;
  read(text, size, files);

  return 0;
}
