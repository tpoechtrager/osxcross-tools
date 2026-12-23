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
#include <cstdio>
#include <cstdlib>

#include "common/base/util/bytes.h"
#include "common/base/util/civil-time.h"
#include "common/base/util/text.h"
#include "common/base/xml/writer.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/range.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/zlib.h"

namespace archive {

namespace {

const uint64_t CmsSlotSize = 6144;
const uint64_t CmsSlotSizeStamped = 9216;
const uint64_t ChecksumSize = 20;
const size_t HeaderSize = 28;

// A heap range that an element of the table refers to.
struct Piece {
  xml::Element *offset; // the <offset> element, rewritten
  uint64_t oldOffset;
  uint64_t length;
  uint64_t newOffset;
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

xml::Element makeElement(const std::string &name,
                         const std::string &text = std::string()) {
  xml::Element element;
  element.name = name;
  element.text = text;
  return element;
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
      piece.newOffset = 0;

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

std::string formatTime(int64_t seconds) {
  const util::CivilTime time = util::toCivilTime(seconds);
  char buffer[64];
  snprintf(buffer, sizeof(buffer), "%04lld-%02d-%02dT%02d:%02d:%02d",
           static_cast<long long>(time.year), time.month, time.day,
           time.hour, time.minute, time.second);
  return buffer;
}

// Base64 with a line feed after every 72 characters, as in <X509Certificate>
// of Apple's tables.
std::string wrapBase64(const util::Bytes &der) {
  const std::string text = util::encodeBase64(util::toString(der));
  std::string out;

  for (size_t at = 0; at < text.size(); at += 72) {
    if (at != 0)
      out += '\n';

    out += text.substr(at, 72);
  }

  return out;
}

xml::Element makeSignature(const std::string &name, const std::string &style,
                           uint64_t offset, uint64_t size,
                           const std::vector<util::Bytes> &certificates) {
  xml::Element signature = makeElement(name);
  signature.attributes.push_back({"style", style});
  signature.children.push_back(makeElement("offset", std::to_string(offset)));
  signature.children.push_back(makeElement("size", std::to_string(size)));
  xml::Element keyInfo = makeElement("KeyInfo");
  keyInfo.attributes.push_back({"xmlns", "http://www.w3.org/2000/09/xmldsig#"});
  xml::Element data = makeElement("X509Data");

  for (const util::Bytes &der : certificates)
    data.children.push_back(makeElement("X509Certificate", wrapBase64(der)));

  keyInfo.children.push_back(data);
  signature.children.push_back(keyInfo);
  return signature;
}

void putBE(std::string &out, uint64_t value, int bytes) {
  for (int shift = (bytes - 1) * 8; shift >= 0; shift -= 8)
    out += static_cast<char>((value >> shift) & 0xff);
}

} // unnamed namespace

bool signXar(const Source &input, const XarSignSettings &settings,
             compress::Sink &output, std::string &error) {
  if (settings.identity == nullptr || settings.identity->chain.empty()) {
    error = "no signing identity";
    return false;
  }

  const x509::Identity &identity = *settings.identity;

  if (identity.key.type != x509::RSA_KEY) {
    error = "package signatures need an RSA key";
    return false;
  }

  size_t rsaSize = identity.key.rsa.modulus.size();
  const util::Bytes &modulus = identity.key.rsa.modulus;
  size_t lead = 0;

  while (lead < modulus.size() && modulus[lead] == 0)
    ++lead;

  rsaSize -= lead;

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

  // The new table: creation-time, checksum, signature, x-signature, then
  // what the old table had.
  std::vector<xml::Element> kept;

  for (xml::Element &child : toc->children) {
    if (child.name != "creation-time" && child.name != "checksum" &&
        child.name != "signature" && child.name != "x-signature")
      kept.push_back(child);
  }

  std::vector<Piece> pieces;
  xml::Element body = makeElement("toc");
  body.children = kept;

  if (!collectPieces(body, pieces, error))
    return false;

  const uint64_t cmsSlot =
      settings.timestamper ? CmsSlotSizeStamped : CmsSlotSize;
  const uint64_t slotsEnd = ChecksumSize + rsaSize + cmsSlot;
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

  uint64_t cursor = slotsEnd;
  uint64_t previousEnd = 0;

  for (size_t index : order) {
    Piece &piece = pieces[index];

    if (piece.length != 0 && piece.oldOffset < previousEnd) {
      error = "two members share or overlap a range of the heap";
      return false;
    }

    if (piece.length != 0)
      previousEnd = piece.oldOffset + piece.length;

    piece.newOffset = cursor;
    piece.offset->text = std::to_string(cursor);
    cursor += piece.length;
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

  std::vector<util::Bytes> certificates;

  for (const x509::Certificate &certificate : identity.chain)
    certificates.push_back(certificate.der);

  xml::Element checksum = makeElement("checksum");
  checksum.attributes.push_back({"style", "sha1"});
  checksum.children.push_back(makeElement("offset", "0"));
  checksum.children.push_back(
      makeElement("size", std::to_string(ChecksumSize)));

  // Attributes and other elements, such as <subdoc>, stay.
  xml::Element newToc = makeElement("toc");
  newToc.attributes = toc->attributes;
  newToc.children.push_back(
      makeElement("creation-time", formatTime(settings.signingTime)));
  newToc.children.push_back(checksum);
  newToc.children.push_back(makeSignature("signature", "RSA", ChecksumSize,
                                          rsaSize, certificates));
  newToc.children.push_back(makeSignature("x-signature", "CMS",
                                          ChecksumSize + rsaSize, cmsSlot,
                                          certificates));
  newToc.children.insert(newToc.children.end(), body.children.begin(),
                         body.children.end());
  xml::Element newRoot = makeElement("xar");
  newRoot.attributes = root.attributes;

  for (const xml::Element &child : root.children)
    newRoot.children.push_back(&child == toc ? newToc : child);

  std::string text;

  if (!xml::write(newRoot, xml::WriteSettings(), text, error)) {
    error = "cannot write the table of contents: " + error;
    return false;
  }

  std::vector<uint8_t> compressed;

  if (!compress::encodeZlib(settings.zlibLevel,
                            reinterpret_cast<const uint8_t *>(text.data()),
                            text.size(), compressed, error))
    return false;

  const util::Bytes digest = crypto::hash(crypto::SHA1, compressed);
  util::Bytes rsaSignature;

  if (!crypto::getBackend().signRSA(identity.key.rsa, crypto::SHA1,
                                    digest.data(), digest.size(),
                                    rsaSignature, error))
    return false;

  if (rsaSignature.size() != rsaSize) {
    error = "the RSA signature has an unexpected size";
    return false;
  }

  util::Bytes cms;

  if (!cms::signPackage(identity, digest, settings.signingTime, cms, error,
                        settings.timestamper))
    return false;

  if (cms.size() > cmsSlot) {
    error = "the CMS signature (" + std::to_string(cms.size()) +
            " bytes) does not fit into its slot of " +
            std::to_string(cmsSlot) + " bytes";
    return false;
  }

  cms.resize(static_cast<size_t>(cmsSlot), 0);

  std::string head("xar!", 4);
  putBE(head, HeaderSize, 2);
  putBE(head, 1, 2);
  putBE(head, compressed.size(), 8);
  putBE(head, text.size(), 8);
  putBE(head, 1, 4); // SHA-1

  if (!output.write(reinterpret_cast<const uint8_t *>(head.data()),
                    head.size()) ||
      !output.write(compressed.data(), compressed.size()) ||
      !output.write(digest.data(), digest.size()) ||
      !output.write(rsaSignature.data(), rsaSignature.size()) ||
      !output.write(cms.data(), cms.size())) {
    error = "cannot write the output";
    return false;
  }

  for (size_t index : order) {
    const Piece &piece = pieces[index];

    if (!copyRange(input, heapStart + piece.oldOffset, piece.length, output,
                   error))
      return false;
  }

  return true;
}

} // namespace archive
