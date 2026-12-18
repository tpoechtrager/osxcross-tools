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

// libFuzzer target for archive/xml (see fuzz.cpp for the others). Errors in
// the input are fine; crashes, hangs and sanitizer reports are not.

#include <cstddef>
#include <cstdint>
#include <string>

#include "common/formats/archive/xml.h"

namespace {

size_t countNodes(const archive::XmlNode &node) {
  size_t count = 1;

  for (const archive::XmlNode &child : node.children)
    count += countNodes(child);

  return count;
}

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  archive::XmlNode root;
  std::string error;
  // A low limit of elements, so that the limit is reached.
  const size_t limit = 1 + (size & 0xff);

  if (archive::parseXml(data, size, root, error, limit)) {
    if (countNodes(root) > limit)
      __builtin_trap();

    // The accessors on what was read.
    root.trimmedText();
    std::string value;

    if (!root.attributes.empty() &&
        !root.attribute(root.attributes[0].first, value))
      __builtin_trap();

    if (!root.children.empty() &&
        root.child(root.children[0].name) == nullptr)
      __builtin_trap();
  } else if (error.empty()) {
    __builtin_trap();
  }

  return 0;
}
