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

#include <algorithm>
#include <cstring>

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "common/base/util/text.h"
#include "common/formats/compress/bzip2.h"
#include "common/formats/compress/xz.h"
#include "common/formats/compress/zlib.h"
#include "common/base/xml/element.h"

namespace archive {

namespace {

const size_t HeaderSize = 28;
// The pieces in which a stored member is copied.
const size_t CopySize = 1u << 20;
// The most elements in the table of contents, and the deepest nesting: that
// of the files below <xar> and <toc>, with <data> and what is in it.
const size_t MaxTocElements = 4u * 1000 * 1000;
const size_t MaxTocDepth = MaxXarDepth + 4;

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

// The message for an error of the XML reader, with the byte offset.
std::string describeXmlError(const xml::Error &error) {
  const char *text;

  switch (error.code) {
  case xml::Error::NAME_EXPECTED:
    text = "name expected";
    break;
  case xml::Error::UNTERMINATED_START_TAG:
    text = "unterminated start tag";
    break;
  case xml::Error::SLASH_NOT_GT:
    text = "'>' expected after '/'";
    break;
  case xml::Error::SPACE_EXPECTED:
    text = "white space expected between attributes";
    break;
  case xml::Error::EQUALS_EXPECTED:
    text = "'=' expected after an attribute name";
    break;
  case xml::Error::QUOTE_EXPECTED:
    text = "quoted attribute value expected";
    break;
  case xml::Error::UNTERMINATED_ATTRIBUTE:
    text = "unterminated attribute value";
    break;
  case xml::Error::LT_IN_ATTRIBUTE:
    text = "'<' in an attribute value";
    break;
  case xml::Error::DUPLICATE_ATTRIBUTE:
    text = "attribute given twice";
    break;
  case xml::Error::END_TAG_NOT_CLOSED:
    text = "'>' expected in the end tag";
    break;
  case xml::Error::UNTERMINATED_COMMENT:
    text = "unterminated comment";
    break;
  case xml::Error::UNTERMINATED_PI:
    text = "unterminated processing instruction";
    break;
  case xml::Error::UNTERMINATED_CDATA:
    text = "unterminated CDATA section";
    break;
  case xml::Error::UNTERMINATED_DOCTYPE:
    text = "unterminated DOCTYPE";
    break;
  case xml::Error::UNTERMINATED_REFERENCE:
    text = "unterminated entity";
    break;
  case xml::Error::UNKNOWN_ENTITY:
    text = "unknown entity";
    break;
  case xml::Error::INVALID_CHAR_REFERENCE:
    text = "invalid character reference";
    break;
  case xml::Error::TOO_DEEP:
    text = "elements nested too deep";
    break;
  case xml::Error::TOO_MANY_ELEMENTS:
    text = "too many elements";
    break;
  case xml::Error::MISMATCHED_END_TAG:
    text = "mismatched end tag";
    break;
  case xml::Error::UNTERMINATED_ELEMENT:
    text = "unterminated element";
    break;
  case xml::Error::NO_ROOT_ELEMENT:
  case xml::Error::EXPECTED_ELEMENT:
    text = "no root element";
    break;
  case xml::Error::DATA_AFTER_ROOT:
    text = "data after the root element";
    break;
  default:
    return "invalid XML";
  }

  return std::string(text) + " at offset " + std::to_string(error.offset);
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

// Days since 1970-01-01 of a date of the proleptic Gregorian calendar.
int64_t daysFromCivil(int64_t year, unsigned month, unsigned day) {
  year -= month <= 2;
  const int64_t era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yearOfEra = static_cast<unsigned>(year - era * 400);
  const unsigned dayOfYear =
      (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
  const unsigned dayOfEra =
      yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
  return era * 146097 + static_cast<int64_t>(dayOfEra) - 719468;
}

// Reads "YYYY-MM-DDTHH:MM:SS", optionally followed by "Z" (xar and bsdtar
// write UTC) into seconds since 1970.
bool parseTime(const std::string &text, int64_t &seconds) {
  const size_t length = text.size() == 20 && text[19] == 'Z' ? 19 : text.size();

  if (length != 19 || text[4] != '-' || text[7] != '-' || text[10] != 'T' ||
      text[13] != ':' || text[16] != ':')
    return false;

  int64_t number[6];
  static const size_t Starts[6] = {0, 5, 8, 11, 14, 17};
  static const size_t Lengths[6] = {4, 2, 2, 2, 2, 2};

  for (size_t i = 0; i < 6; i++) {
    number[i] = 0;

    for (size_t j = 0; j < Lengths[i]; j++) {
      const char c = text[Starts[i] + j];

      if (c < '0' || c > '9')
        return false;

      number[i] = number[i] * 10 + (c - '0');
    }
  }

  if (number[1] < 1 || number[1] > 12 || number[2] < 1 || number[2] > 31 ||
      number[3] > 23 || number[4] > 59 || number[5] > 60)
    return false;

  seconds = daysFromCivil(number[0], static_cast<unsigned>(number[1]),
                          static_cast<unsigned>(number[2])) * 86400 +
            number[3] * 3600 + number[4] * 60 + number[5];
  return true;
}

// An unsigned number in the given base (8 for <mode>, 10 for <uid>) that fits
// into 32 bits.
bool parseSmall(const std::string &text, unsigned base, uint32_t &value) {
  if (text.empty() || text.size() > 11)
    return false;

  uint64_t result = 0;

  for (char c : text) {
    if (c < '0' || c >= static_cast<char>('0' + base))
      return false;

    result = result * base + static_cast<uint64_t>(c - '0');
  }

  if (result > 0xffffffffu)
    return false;

  value = static_cast<uint32_t>(result);
  return true;
}

// The permissions, the owner and the time of an entry. A field that is missing
// or not valid is left out.
void readMetadata(const xml::Element &node, XarFile &file) {
  if (const xml::Element *mode = node.findChild("mode"))
    file.hasMode = parseSmall(mode->trimmedText(), 8, file.mode);

  if (const xml::Element *uid = node.findChild("uid"))
    file.hasUid = parseSmall(uid->trimmedText(), 10, file.uid);

  if (const xml::Element *gid = node.findChild("gid"))
    file.hasGid = parseSmall(gid->trimmedText(), 10, file.gid);

  if (const xml::Element *user = node.findChild("user"))
    file.user = user->trimmedText();

  if (const xml::Element *group = node.findChild("group"))
    file.group = group->trimmedText();

  if (const xml::Element *mtime = node.findChild("mtime"))
    file.hasMtime = parseTime(mtime->trimmedText(), file.mtime);
}

void readChecksum(const xml::Element *node, std::string &style,
                  std::string &digest) {
  if (node == nullptr)
    return;

  node->attribute("style", style);
  // Apple's packages of 2011 write "SHA1".
  style = util::asciiLower(style);
  digest = node->trimmedText();
}

bool readNumber(const xml::Element &parent, const char *name, uint64_t &value,
                const std::string &path, std::string &error) {
  const xml::Element *node = parent.findChild(name);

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

// The <ea> elements of a <file>. One that cannot be read does not fail the
// archive, as most readers have no use for it.
std::vector<XarAttribute> readAttributes(const xml::Element &node,
                                         const std::string &path) {
  std::vector<XarAttribute> attributes;

  for (const xml::Element &ea : node.children) {
    if (ea.name != "ea")
      continue;

    XarAttribute attribute;
    XarFile &data = attribute.data;
    data.path = path;

    if (const xml::Element *name = ea.findChild("name"))
      attribute.name = name->text;

    std::string unused;
    data.hasData =
        !attribute.name.empty() &&
        attribute.name.find('\0') == std::string::npos &&
        readNumber(ea, "offset", data.offset, path, unused) &&
        readNumber(ea, "length", data.length, path, unused) &&
        readNumber(ea, "size", data.size, path, unused);

    if (const xml::Element *encoding = ea.findChild("encoding")) {
      encoding->attribute("style", data.encodingStyle);
      data.encoding = encodingOf(data.encodingStyle);
    }

    readChecksum(ea.findChild("archived-checksum"),
                 data.archivedChecksumStyle, data.archivedChecksum);
    readChecksum(ea.findChild("extracted-checksum"),
                 data.extractedChecksumStyle, data.extractedChecksum);
    attributes.push_back(attribute);
  }

  return attributes;
}

// Adds the <file> elements of 'parent' to 'out', each followed by what is in
// it. 'pathBytes' counts the lengths of the paths.
bool readFiles(const xml::Element &parent, const std::string &prefix,
               unsigned depth, std::vector<XarFile> &out,
               std::vector<std::vector<XarAttribute> > &attributes,
               uint64_t &pathBytes, std::string &error) {
  if (depth > MaxXarDepth) {
    error = "directories nested too deep";
    return false;
  }

  for (const xml::Element &node : parent.children) {
    if (node.name != "file")
      continue;

    XarFile file;
    const xml::Element *name = node.findChild("name");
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

    pathBytes += prefix.size() + 1 + text.size();

    if (pathBytes > MaxXarPathBytes) {
      error = "the paths of the entries are too long";
      return false;
    }

    file.path = prefix.empty() ? text : prefix + "/" + text;
    node.attribute("id", file.id);

    if (const xml::Element *type = node.findChild("type")) {
      file.type = type->trimmedText();
      type->attribute("link", file.typeLink);
    }

    if (const xml::Element *link = node.findChild("link")) {
      // White space is a part of the target, unlike that of a number.
      file.linkTarget = link->text;
      link->attribute("type", file.linkType);
    }

    readMetadata(node, file);

    if (const xml::Element *data = node.findChild("data")) {
      file.hasData = true;

      if (!readNumber(*data, "offset", file.offset, file.path, error) ||
          !readNumber(*data, "length", file.length, file.path, error) ||
          !readNumber(*data, "size", file.size, file.path, error))
        return false;

      if (const xml::Element *encoding = data->findChild("encoding")) {
        encoding->attribute("style", file.encodingStyle);
        file.encoding = encodingOf(file.encodingStyle);
      }

      readChecksum(data->findChild("archived-checksum"),
                   file.archivedChecksumStyle, file.archivedChecksum);
      readChecksum(data->findChild("extracted-checksum"),
                   file.extractedChecksumStyle, file.extractedChecksum);
    }

    // A copy: 'out' grows while the entries below this one are added.
    const std::string path = file.path;
    out.push_back(file);
    attributes.push_back(readAttributes(node, path));

    if (!readFiles(node, path, depth + 1, out, attributes, pathBytes, error))
      return false;
  }

  return true;
}

// The stored bytes of a member, for the stream decoders.
class RangeInput : public compress::StreamInput {
public:
  RangeInput(const Source &source, uint64_t offset, uint64_t length)
      : source(source), position(offset), left(length) {}

  bool read(uint8_t *buffer, size_t capacity, size_t &count,
            std::string &error) override {
    count = static_cast<size_t>(std::min<uint64_t>(capacity, left));

    if (!source.read(position, buffer, count, error))
      return false;

    position += count;
    left -= count;
    return true;
  }

private:
  const Source &source;
  uint64_t position;
  uint64_t left;
};

// Passes the bytes on and refuses more than the size of the member. The
// reason stays in 'error', because the decoders report only that the output
// failed.
class LimitSink : public compress::Sink {
public:
  LimitSink(compress::Sink &sink, uint64_t limit, const std::string &path)
      : count(0), sink(sink), limit(limit), path(path) {}

  bool write(const uint8_t *data, size_t size) override {
    if (size > limit - count) {
      error = "'" + path + "' decodes to more than its size";
      return false;
    }

    count += size;
    return sink.write(data, size);
  }

  std::string error;
  uint64_t count;

private:
  compress::Sink &sink;
  uint64_t limit;
  std::string path;
};

// <offset>, <size> and <KeyInfo><X509Data><X509Certificate>... of a
// signature element (XML Signature, as xar writes it).
XarSignature readSignature(const xml::Element &node, XarSignature signature) {
  const xml::Element *offsetNode = node.findChild("offset");
  const xml::Element *sizeNode = node.findChild("size");
  signature.valid = offsetNode != nullptr && sizeNode != nullptr &&
                    parseNumber(offsetNode->trimmedText(), signature.offset) &&
                    parseNumber(sizeNode->trimmedText(), signature.size);
  const xml::Element *keyInfo = node.findChild("KeyInfo");
  const xml::Element *data =
      keyInfo != nullptr ? keyInfo->findChild("X509Data") : nullptr;

  if (data == nullptr)
    return signature;

  for (const xml::Element *certificate :
       data->findChildren("X509Certificate")) {
    std::string der;

    if (!util::decodeBase64(certificate->text, der) || der.empty()) {
      signature.valid = false;
      continue;
    }

    signature.certificates.push_back(util::toBytes(der));
  }

  return signature;
}

} // unnamed namespace

bool XarReader::open(const Source &input, std::string &error) {
  source = nullptr;
  entries.clear();
  attributeList.clear();
  checksumStyle.clear();
  signatures.clear();
  signatureList.clear();
  digest.clear();
  tocStored = tocDecoded = 0;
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

  if (tocSize > MaxXarTocSize) {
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

  std::vector<uint8_t> tocDigest;
  xml::Settings settings;
  settings.maxDepth = MaxTocDepth;
  settings.maxElements = MaxTocElements;
  xml::Element root;
  xml::Error xmlError;

  if (!xml::parse(reinterpret_cast<const char *>(toc.data()), toc.size(),
                  settings, root, xmlError)) {
    error = "invalid XAR table of contents: " + describeXmlError(xmlError);
    return false;
  }

  const xml::Element *table =
      root.name == "xar" ? root.findChild("toc") : nullptr;

  if (table == nullptr) {
    error = "the XAR table of contents has no <toc>";
    return false;
  }

  if (const xml::Element *checksum = table->findChild("checksum")) {
    checksum->attribute("style", checksumStyle);

    // The digest of the compressed table is in the heap (at 'offset', and
    // the table's size is the 'size' of the digest). It is small, so it is
    // always checked. Other kinds than SHA-1 and SHA-256 are not.
    uint64_t at = 0, size = 0;
    const xml::Element *offsetNode = checksum->findChild("offset");
    const xml::Element *sizeNode = checksum->findChild("size");

    if (offsetNode != nullptr && sizeNode != nullptr &&
        parseNumber(offsetNode->trimmedText(), at) &&
        parseNumber(sizeNode->trimmedText(), size) &&
        ((checksumStyle == "sha1" && size == 20) ||
         (checksumStyle == "sha256" && size == 32))) {
      const uint64_t heapStart = static_cast<uint64_t>(headerSize) + tocLength;
      uint8_t stored[32];

      if (at > input.size() || size > input.size() - at ||
          heapStart > input.size() - at - size) {
        error = "the checksum of the XAR table of contents is cut off";
        return false;
      }

      if (!input.read(heapStart + at, stored, static_cast<size_t>(size),
                      error))
        return false;

      const crypto::Bytes computed = crypto::hash(
          size == 20 ? crypto::SHA1 : crypto::SHA256, compressed.data(),
          compressed.size());

      if (computed.size() != size ||
          memcmp(stored, computed.data(), static_cast<size_t>(size)) != 0) {
        error = "the checksum of the XAR table of contents does not match: "
                "the file is damaged";
        return false;
      }

      tocDigest.assign(stored, stored + size);
    }
  }

  std::vector<std::string> styles;
  std::vector<XarSignature> found;

  for (const xml::Element &node : table->children) {
    if (node.name == "signature" || node.name == "x-signature") {
      XarSignature signature;
      signature.extended = node.name == "x-signature";
      node.attribute("style", signature.style);
      styles.push_back(signature.style);
      found.push_back(readSignature(node, signature));
    }
  }

  std::vector<XarFile> files;
  uint64_t pathBytes = 0;

  std::vector<std::vector<XarAttribute> > attributes;

  if (!readFiles(*table, std::string(), 0, files, attributes, pathBytes,
                 error))
    return false;

  if (keepTable)
    tableRoot = root;

  entries.swap(files);
  attributeList.swap(attributes);
  signatures.swap(styles);
  signatureList.swap(found);
  digest.swap(tocDigest);
  tocStored = tocLength;
  tocDecoded = tocSize;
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

bool XarReader::readData(const XarFile &file, compress::Sink &sink,
                         std::string &error) const {
  uint64_t offset = 0, length = 0;

  if (!dataRange(file, offset, length, error))
    return false;

  if (file.encoding == XarFile::UNKNOWN_ENCODING) {
    error = "'" + file.path + "' has the unknown encoding '" +
            file.encodingStyle + "'";
    return false;
  }

  LimitSink limited(sink, file.size, file.path);
  bool ok = true;

  if (file.encoding == XarFile::STORED) {
    std::vector<uint8_t> buffer(CopySize);

    for (uint64_t done = 0; ok && done < length;) {
      const size_t part =
          static_cast<size_t>(std::min<uint64_t>(buffer.size(), length - done));
      ok = source->read(offset + done, buffer.data(), part, error) &&
           limited.write(buffer.data(), part);

      if (!ok && error.empty())
        error = limited.error.empty() ? "cannot write the output"
                                      : limited.error;

      done += part;
    }
  } else {
    RangeInput input(*source, offset, length);

    switch (file.encoding) {
    case XarFile::ZLIB:
      ok = compress::decodeZlibStream(input, limited, error);
      break;
    case XarFile::BZIP2:
      ok = compress::decodeBzip2Stream(input, limited, error);
      break;
    case XarFile::XZ:
      ok = compress::decodeXzStream(input, limited, error);
      break;
    default:
      ok = compress::decodeXzStream(input, limited, error, /*allowLzma=*/true);
      break;
    }

    if (!ok && !limited.error.empty())
      error = limited.error;
  }

  if (!ok) {
    error = "'" + file.path + "': " + error;
    return false;
  }

  if (limited.count != file.size) {
    error = "'" + file.path + "' decodes to " + std::to_string(limited.count) +
            " bytes, but its size is " + std::to_string(file.size);
    return false;
  }

  return true;
}

} // namespace archive
