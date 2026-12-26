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

#include <algorithm>
#include <cstdlib>

#include "common/base/util/bytes.h"
#include "common/base/util/text.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/range.h"
#include "common/formats/archive/xar.h"

namespace archive {

namespace {

// A heap range that an element of the table refers to.
struct Piece {
  xml::Element *offset; // the <offset> element, rewritten
  uint64_t oldOffset;
  uint64_t length;
  std::string checksumStyle; // of <archived-checksum>, in lower case
  std::string checksum;      // hexadecimal, in lower case; may be empty
};

bool parseNumber(const std::string &text, uint64_t &value) {
  const std::string trimmed = util::trimSpace(text);

  if (trimmed.empty() || trimmed.size() > 19)
    return false;

  value = 0;

  for (char c : trimmed) {
    if (c < '0' || c > '9')
      return false;

    value = value * 10 + static_cast<uint64_t>(c - '0');
  }

  return true;
}

xml::Element *findChild(xml::Element &element, const std::string &name) {
  for (xml::Element &child : element.children) {
    if (child.name == name)
      return &child;
  }

  return nullptr;
}

// Finds the heap ranges below 'element': <data> and <ea> elements. Any
// other element with an <offset> is refused, as it may be a range that
// would have to move.
bool collectPieces(xml::Element &element, std::vector<Piece> &pieces,
                   std::string &error) {
  for (xml::Element &child : element.children) {
    if (xml::Element *offset = findChild(child, "offset")) {
      xml::Element *length = findChild(child, "length");
      Piece piece;
      piece.offset = offset;

      if (const xml::Element *checksum =
              findChild(child, "archived-checksum")) {
        checksum->attribute("style", piece.checksumStyle);
        piece.checksumStyle = util::asciiLower(piece.checksumStyle);
        piece.checksum = util::asciiLower(checksum->trimmedText());
      }

      if ((child.name != "data" && child.name != "ea") || length == nullptr ||
          !parseNumber(offset->text, piece.oldOffset) ||
          !parseNumber(length->text, piece.length)) {
        error = "the table of contents has an element <" + child.name +
                "> with a heap reference that cannot be rewritten";
        return false;
      }

      pieces.push_back(piece);
    }

    if (!collectPieces(child, pieces, error))
      return false;
  }

  return true;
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
  std::vector<Piece> pieces;

  if (!collectPieces(*toc, pieces, error))
    return false;

  const uint64_t heapStart = reader.heapOffset();
  const uint64_t total = input.size();
  std::vector<size_t> order;

  for (size_t i = 0; i < pieces.size(); ++i) {
    const Piece &piece = pieces[i];

    if (heapStart > total || piece.oldOffset > total - heapStart ||
        piece.length > total - heapStart - piece.oldOffset) {
      error = "a member is outside of the archive";
      return false;
    }

    order.push_back(i);
  }

  std::stable_sort(order.begin(), order.end(), [&pieces](size_t a, size_t b) {
    return pieces[a].oldOffset < pieces[b].oldOffset;
  });

  uint64_t previousEnd = 0;

  for (size_t index : order) {
    Piece &piece = pieces[index];

    if (piece.length != 0 && piece.oldOffset < previousEnd) {
      error = "two members share or overlap a range of the heap";
      return false;
    }

    if (piece.length != 0)
      previousEnd = piece.oldOffset + piece.length;

    const uint64_t from = heapStart + piece.oldOffset;
    const uint64_t length = piece.length;
    piece.offset->text = std::to_string(writer.addData(
        length,
        [&input, from, length](compress::Sink &sink, std::string &message) {
          return copyRange(input, from, length, sink, message);
        }));
  }

  // A member that does not match its checksum would give a signed package
  // that no tool accepts. Other hash types are not checked.
  for (const Piece &piece : pieces) {
    const bool sha256 = piece.checksumStyle == "sha256";

    if ((!sha256 && piece.checksumStyle != "sha1") || piece.checksum.empty())
      continue;

    std::string digest;

    if (!hashRange(input, heapStart + piece.oldOffset, piece.length, sha256,
                   digest, error))
      return false;

    if (digest != piece.checksum) {
      error = "the checksum of a member does not match";
      return false;
    }
  }

  return writer.prepare(std::move(root), formatXarTime(settings.signingTime),
                        error) &&
         writer.write(output, error);
}

} // namespace archive
