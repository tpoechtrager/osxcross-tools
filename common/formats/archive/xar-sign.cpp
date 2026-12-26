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

#include "common/formats/archive/xar-sign.h"

#include "common/formats/archive/xar-data.h"
#include "common/formats/archive/xar.h"

namespace archive {

namespace {

xml::Element *findChild(xml::Element &element, const std::string &name) {
  for (xml::Element &child : element.children) {
    if (child.name == name)
      return &child;
  }

  return nullptr;
}

} // unnamed namespace

bool signXar(const Source &input, const XarSignSettings &settings,
             compress::Sink &output, std::string &error) {
  XarWriter writer;

  if (!writer.sign(settings, error))
    return false;

  XarReader reader;
  reader.setKeepTable(true);

  if (!reader.open(input, error))
    return false;

  xml::Element root = reader.getTable();
  xml::Element *toc = findChild(root, "toc");

  if (toc == nullptr) {
    error = "the table of contents has no <toc>";
    return false;
  }

  // What the old table had but its own creation time, checksum and
  // signatures. Attributes and other elements, such as <subdoc>, stay.
  std::vector<xml::Element> kept;

  for (xml::Element &child : toc->children) {
    if (child.name != "creation-time" && child.name != "checksum" &&
        child.name != "signature" && child.name != "x-signature")
      kept.push_back(child);
  }

  toc->children.swap(kept);
  const uint64_t heapStart = reader.heapOffset();

  if (!checkXarData(*toc, input, heapStart, error))
    return false;

  moveXarData(*toc, input, heapStart, writer);

  return writer.prepare(std::move(root), formatXarTime(settings.signingTime),
                        error) &&
         writer.write(output, error);
}

} // namespace archive
