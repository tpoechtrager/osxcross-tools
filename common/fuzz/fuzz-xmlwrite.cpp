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

// libFuzzer target for xml/writer (see fuzz.cpp for the others): a document
// that the reader of the XAR tables takes is written again. The writer either
// refuses the tree and leaves the output alone, or what it writes parses back
// to the same tree, and writing that tree gives the same bytes. Errors in the
// input are fine; crashes, hangs and sanitizer reports are not.

#include <cstddef>
#include <cstdint>
#include <string>

#include "common/base/util/text.h"
#include "common/base/xml/element.h"
#include "common/base/xml/writer.h"

namespace {

// The text of an element with children is only indentation.
void compare(const xml::Element &a, const xml::Element &b) {
  if (a.name != b.name || a.attributes != b.attributes ||
      a.children.size() != b.children.size())
    __builtin_trap();

  if (a.children.empty() ? a.text != b.text
                         : !util::trimSpace(b.text).empty())
    __builtin_trap();

  for (size_t i = 0; i < a.children.size(); ++i)
    compare(a.children[i], b.children[i]);
}

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  xml::Settings settings;
  settings.maxElements = 1000;
  xml::Element tree;
  xml::Error error;

  if (!xml::parse(reinterpret_cast<const char *>(data), size, settings, tree,
                  error))
    return 0;

  std::string text = "kept", reason;

  if (!xml::write(tree, xml::WriteSettings(), text, reason)) {
    if (text != "kept" || reason.empty())
      __builtin_trap();

    return 0;
  }

  xml::Element again;

  if (!xml::parse(text.data() + 4, text.size() - 4, settings, again, error))
    __builtin_trap();

  compare(tree, again);
  std::string second = "kept";

  if (!xml::write(again, xml::WriteSettings(), second, reason) ||
      second != text)
    __builtin_trap();

  return 0;
}
