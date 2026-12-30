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

#include "common/formats/archive/xar-data.h"

#include <algorithm>
#include <memory>
#include <set>
#include <vector>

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

      // A second one would not be rewritten, and a reader may take it.
      std::set<std::string> fields;

      for (const xml::Element &field : child.children) {
        if ((field.name == "offset" || field.name == "length" ||
             field.name == "size" || field.name == "archived-checksum" ||
             field.name == "extracted-checksum") &&
            !fields.insert(field.name).second) {
          error = "the table of contents has an element <" + child.name +
                  "> with <" + field.name + "> twice";
          return false;
        }
      }

      if ((child.name != "data" && child.name != "ea") || length == nullptr ||
          !parseNumber(offset->trimmedText(), piece.oldOffset) ||
          !parseNumber(length->trimmedText(), piece.length)) {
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

// Passes on what goes through it and hashes it.
class HashingSink : public compress::Sink {
public:
  HashingSink(compress::Sink &output, crypto::Hasher &hasher)
      : output(output), hasher(hasher) {}

  bool write(const uint8_t *data, size_t size) override {
    hasher.update(data, size);
    return output.write(data, size);
  }

private:
  compress::Sink &output;
  crypto::Hasher &hasher;
};

// Whether the checksum of the piece can be checked, and with which algorithm.
bool getAlgorithm(const Piece &piece, crypto::HashAlgorithm &algorithm) {
  algorithm =
      piece.checksumStyle == "sha256" ? crypto::SHA256 : crypto::SHA1;
  return !piece.checksum.empty() &&
         (piece.checksumStyle == "sha256" || piece.checksumStyle == "sha1");
}

// Copies the range and checks it against its checksum again: the input may
// have changed since it was checked.
bool copyPiece(const Source &input, uint64_t from, const Piece &piece,
               compress::Sink &output, std::string &error) {
  crypto::HashAlgorithm algorithm;

  if (!getAlgorithm(piece, algorithm))
    return copyRange(input, from, piece.length, output, error);

  const std::unique_ptr<crypto::Hasher> hasher =
      crypto::getBackend().createHasher(algorithm);
  HashingSink hashed(output, *hasher);

  if (!copyRange(input, from, piece.length, hashed, error))
    return false;

  std::vector<uint8_t> digest(crypto::getDigestSize(algorithm));
  hasher->finish(digest.data());

  if (util::toHex(digest.data(), digest.size()) != piece.checksum) {
    error = "the input changed while it was copied";
    return false;
  }

  return true;
}

// The ranges below 'element', sorted by their offsets.
bool getPieces(xml::Element &element, std::vector<Piece> &pieces,
               std::string &error) {
  if (!collectPieces(element, pieces, error))
    return false;

  std::stable_sort(pieces.begin(), pieces.end(),
                   [](const Piece &a, const Piece &b) {
                     return a.oldOffset < b.oldOffset;
                   });
  return true;
}

// Adds to 'end' the ranges below 'element', which are relative to the heap.
bool addRanges(const xml::Element &element, uint64_t limit, uint64_t &end,
               std::string &error) {
  for (const xml::Element &child : element.children) {
    const xml::Element *offsetNode = child.findChild("offset");

    if (offsetNode != nullptr) {
      // <data> and <ea> have <length> (and <size>, the decoded one), the
      // checksum and the signatures <size>.
      const bool isData = child.name == "data" || child.name == "ea";
      const bool isOther = child.name == "checksum" ||
                           child.name == "signature" ||
                           child.name == "x-signature";
      const xml::Element *sizeNode =
          child.findChild(isData ? "length" : "size");
      uint64_t offset = 0, size = 0;

      if ((!isData && !isOther) || sizeNode == nullptr ||
          !parseNumber(offsetNode->trimmedText(), offset) ||
          !parseNumber(sizeNode->trimmedText(), size)) {
        error = "the table of contents has an element <" + child.name +
                "> with a heap reference that is not understood";
        return false;
      }

      // Both are below 2^63.
      if (offset + size > limit) {
        error = "the table of contents refers to data beyond the file";
        return false;
      }

      end = std::max(end, offset + size);
    }

    if (!addRanges(child, limit, end, error))
      return false;
  }

  return true;
}

} // unnamed namespace

bool getXarHeapEnd(const XarReader &reader, uint64_t &end,
                   std::string &error) {
  const uint64_t heap = reader.heapOffset();
  const uint64_t total = reader.getSource().size();

  if (reader.getTable().name != "xar" || heap > total) {
    error = "the table of contents was not kept";
    return false;
  }

  uint64_t length = 0;

  if (!addRanges(reader.getTable(), total - heap, length, error))
    return false;

  end = heap + length;
  return true;
}

bool checkXarData(xml::Element &element, const Source &input,
                  uint64_t heapStart, std::string &error) {
  std::vector<Piece> pieces;

  if (!getPieces(element, pieces, error))
    return false;

  const uint64_t total = input.size();
  uint64_t previousEnd = 0;

  for (const Piece &piece : pieces) {
    if (heapStart > total || piece.oldOffset > total - heapStart ||
        piece.length > total - heapStart - piece.oldOffset) {
      error = "a member is outside of the archive";
      return false;
    }

    if (piece.length != 0 && piece.oldOffset < previousEnd) {
      error = "two members share or overlap a range of the heap";
      return false;
    }

    if (piece.length != 0)
      previousEnd = piece.oldOffset + piece.length;
  }

  // A member that does not match its checksum would give a package that no
  // tool accepts. Other hash types are not checked.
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

  return true;
}

void moveXarData(xml::Element &element, const Source &input,
                 uint64_t heapStart, XarWriter &writer) {
  std::vector<Piece> pieces;
  std::string error;

  if (!getPieces(element, pieces, error))
    return;

  for (const Piece &piece : pieces) {
    const uint64_t from = heapStart + piece.oldOffset;
    const uint64_t length = piece.length;
    piece.offset->text = std::to_string(writer.addData(
        length,
        [&input, from, piece](compress::Sink &sink, std::string &message) {
          return copyPiece(input, from, piece, sink, message);
        }));
  }
}

} // namespace archive
