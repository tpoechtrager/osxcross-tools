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

#include "common/formats/archive/xar.h"

#include <cstring>

#include "common/formats/archive/xml.h"
#include "common/util/bytes.h"
#include "common/crypto/builtin/sha.h"
#include "common/util/text.h"
#include "common/formats/compress/zlib.h"

namespace archive {

namespace {

const size_t HeaderSize = 28;
const uint64_t MaxTocSize = 64u << 20;

// An unsigned decimal number without anything else around it (white space is
// fine); at most 2^63 - 1, so that the sums of offsets cannot overflow.
bool parseNumber(const std::string &text, uint64_t &value) {
  if (text.empty() || text.size() > 19)
    return false;

  uint64_t result = 0;

  for (char c : text) {
    if (c < '0' || c > '9')
      return false;

    result = result * 10 + static_cast<uint64_t>(c - '0');
  }

  if (result > static_cast<uint64_t>(INT64_MAX))
    return false;

  value = result;
  return true;
}

XarFile::Encoding encodingOf(const std::string &style) {
  if (style.empty() || style == "application/octet-stream")
    return XarFile::STORED;

  if (style == "application/x-gzip")
    return XarFile::ZLIB;

  if (style == "application/x-bzip2")
    return XarFile::BZIP2;

  if (style == "application/x-xz")
    return XarFile::XZ;

  if (style == "application/x-lzma")
    return XarFile::LZMA;

  return XarFile::UNKNOWN_ENCODING;
}

void readChecksum(const XmlNode *node, std::string &style,
                  std::string &digest) {
  if (node == nullptr)
    return;

  node->attribute("style", style);
  digest = node->trimmedText();
}

bool readNumber(const XmlNode &parent, const char *name, uint64_t &value,
                const std::string &path, std::string &error) {
  const XmlNode *node = parent.child(name);

  if (node == nullptr) {
    error = "'" + path + "' has no <" + name + ">";
    return false;
  }

  if (!parseNumber(node->trimmedText(), value)) {
    error = "'" + path + "' has an invalid <" + name + ">";
    return false;
  }

  return true;
}

// Adds the <file> elements of 'parent' to 'out', each followed by what is in
// it.
bool readFiles(const XmlNode &parent, const std::string &prefix,
               unsigned depth, std::vector<XarFile> &out,
               std::string &error) {
  if (depth > 60) {
    error = "directories nested too deep";
    return false;
  }

  for (const XmlNode &node : parent.children) {
    if (node.name != "file")
      continue;

    XarFile file;
    const XmlNode *name = node.child("name");
    std::string text;

    if (name != nullptr) {
      text = name->text;
      std::string encoding;

      // bsdtar writes names with bytes outside of ASCII as base64.
      if (name->attribute("enctype", encoding) && encoding == "base64") {
        std::string decoded;

        if (!util::decodeBase64(text, decoded)) {
          error = "an entry has an invalid name";
          return false;
        }

        text = decoded;
      }
    }

    if (text.empty() || text.find('\0') != std::string::npos) {
      error = "an entry has no name";
      return false;
    }

    file.path = prefix.empty() ? text : prefix + "/" + text;
    node.attribute("id", file.id);

    if (const XmlNode *type = node.child("type"))
      file.type = type->trimmedText();

    if (const XmlNode *data = node.child("data")) {
      file.hasData = true;

      if (!readNumber(*data, "offset", file.offset, file.path, error) ||
          !readNumber(*data, "length", file.length, file.path, error) ||
          !readNumber(*data, "size", file.size, file.path, error))
        return false;

      if (const XmlNode *encoding = data->child("encoding")) {
        encoding->attribute("style", file.encodingStyle);
        file.encoding = encodingOf(file.encodingStyle);
      }

      readChecksum(data->child("archived-checksum"),
                   file.archivedChecksumStyle, file.archivedChecksum);
      readChecksum(data->child("extracted-checksum"),
                   file.extractedChecksumStyle, file.extractedChecksum);
    }

    // A copy: 'out' grows while the entries below this one are added.
    const std::string path = file.path;
    out.push_back(file);

    if (!readFiles(node, path, depth + 1, out, error))
      return false;
  }

  return true;
}

} // unnamed namespace

bool XarReader::open(const Source &input, std::string &error) {
  source = nullptr;
  entries.clear();
  checksumStyle.clear();
  uint8_t header[HeaderSize];

  if (input.size() < HeaderSize) {
    error = "too short for a XAR archive";
    return false;
  }

  if (!input.read(0, header, HeaderSize, error))
    return false;

  if (memcmp(header, "xar!", 4) != 0) {
    error = "not a XAR archive";
    return false;
  }

  uint16_t headerSize = util::readBE16(header + 4);
  uint16_t version = util::readBE16(header + 6);
  uint64_t tocLength = util::readBE64(header + 8);
  uint64_t tocSize = util::readBE64(header + 16);
  checksumAlgorithm = util::readBE32(header + 24);

  if (headerSize < HeaderSize) {
    error = "invalid XAR header size";
    return false;
  }

  if (version != 1) {
    error = "unsupported XAR version " + std::to_string(version);
    return false;
  }

  if (tocSize > MaxTocSize) {
    error = "the XAR table of contents is too large";
    return false;
  }

  if (headerSize > input.size() || tocLength > input.size() - headerSize) {
    error = "the XAR table of contents is cut off";
    return false;
  }

  std::vector<uint8_t> compressed(static_cast<size_t>(tocLength));

  if (!input.read(headerSize, compressed.data(), compressed.size(), error))
    return false;

  std::vector<uint8_t> toc(static_cast<size_t>(tocSize));
  std::string reason;
  size_t tocUsed = 0;

  if (compress::decodeZlib(compressed.data(), compressed.size(), toc.data(),
                           toc.size(), tocUsed, reason) != compress::ZLIB_OK) {
    error = "cannot decode the XAR table of contents: " + reason;
    return false;
  }

  if (tocUsed != tocSize) {
    error = "the XAR table of contents has the wrong size";
    return false;
  }

  XmlNode root;

  if (!parseXml(toc.data(), toc.size(), root, reason)) {
    error = "invalid XAR table of contents: " + reason;
    return false;
  }

  const XmlNode *table = root.name == "xar" ? root.child("toc") : nullptr;

  if (table == nullptr) {
    error = "the XAR table of contents has no <toc>";
    return false;
  }

  if (const XmlNode *checksum = table->child("checksum")) {
    checksum->attribute("style", checksumStyle);

    // The digest of the compressed table is in the heap (at 'offset', and
    // the table's size is the 'size' of the digest). It is small, so it is
    // always checked. Other kinds than SHA-1 and SHA-256 are not.
    uint64_t at = 0, size = 0;
    const XmlNode *offsetNode = checksum->child("offset");
    const XmlNode *sizeNode = checksum->child("size");

    if (offsetNode != nullptr && sizeNode != nullptr &&
        parseNumber(offsetNode->trimmedText(), at) &&
        parseNumber(sizeNode->trimmedText(), size) &&
        ((checksumStyle == "sha1" && size == util::Sha1::DigestSize) ||
         (checksumStyle == "sha256" && size == util::Sha256::DigestSize))) {
      const uint64_t heapStart = static_cast<uint64_t>(headerSize) + tocLength;
      uint8_t stored[util::Sha256::DigestSize];
      uint8_t computed[util::Sha256::DigestSize];

      if (at > input.size() || size > input.size() - at ||
          heapStart > input.size() - at - size) {
        error = "the checksum of the XAR table of contents is cut off";
        return false;
      }

      if (!input.read(heapStart + at, stored, static_cast<size_t>(size),
                      error))
        return false;

      if (size == util::Sha1::DigestSize) {
        util::Sha1 hash;
        hash.update(compressed.data(), compressed.size());
        hash.finish(computed);
      } else {
        util::Sha256 hash;
        hash.update(compressed.data(), compressed.size());
        hash.finish(computed);
      }

      if (memcmp(stored, computed, static_cast<size_t>(size)) != 0) {
        error = "the checksum of the XAR table of contents does not match: "
                "the file is damaged";
        return false;
      }
    }
  }

  std::vector<XarFile> files;

  if (!readFiles(*table, std::string(), 0, files, error))
    return false;

  entries.swap(files);
  heap = static_cast<uint64_t>(headerSize) + tocLength;
  source = &input;
  return true;
}

const XarFile *XarReader::find(const std::string &path) const {
  for (const XarFile &file : entries) {
    if (file.path == path)
      return &file;
  }

  return nullptr;
}

bool XarReader::dataRange(const XarFile &file, uint64_t &offset,
                          uint64_t &length, std::string &error) const {
  if (!file.hasData) {
    error = "'" + file.path + "' has no data";
    return false;
  }

  uint64_t total = source ? source->size() : 0;

  // The numbers are below 2^63, so the sums cannot wrap around.
  if (heap > total || file.offset > total - heap ||
      file.length > total - heap - file.offset) {
    error = "the data of '" + file.path + "' is cut off";
    return false;
  }

  offset = heap + file.offset;
  length = file.length;
  return true;
}

} // namespace archive
