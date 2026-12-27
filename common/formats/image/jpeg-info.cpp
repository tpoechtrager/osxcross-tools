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

#include "common/formats/image/jpeg-info.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "common/formats/image/bitmap.h"
#include "common/formats/image/exif.h"

namespace image {
namespace {

struct Component {
  uint8_t id;
  uint8_t quantizationTable;
  bool coded; // by a sequential scan or the first DC scan of a progressive one
};

struct Parser {
  const uint8_t *data;
  size_t size;
  JpegInfo &info;
  std::string &error;
  size_t at = 2;
  std::vector<Component> frame;
  unsigned quantizationTables = 0; // one bit for each table
  unsigned wideTables = 0;         // those with 16-bit values
  bool baseline = false;
  bool exif = false;
  unsigned dcTables = 0;
  unsigned acTables = 0;
  unsigned scans = 0;
  // The chunks of the profile by their number from 1.
  std::vector<util::Bytes> profile;
  std::vector<bool> profileSeen;

  Parser(const uint8_t *data, size_t size, JpegInfo &info, std::string &error)
      : data(data), size(size), info(info), error(error) {}

  bool fail(const std::string &text) {
    error = text;
    return false;
  }

  bool readFrame(uint8_t marker, const uint8_t *body, size_t length);
  bool readQuantization(const uint8_t *body, size_t length);
  bool readHuffman(const uint8_t *body, size_t length);
  bool readProfile(const uint8_t *body, size_t length);
  bool readScan(const uint8_t *body, size_t length);
  bool skipEntropy();
  bool run();
};

bool Parser::readFrame(uint8_t marker, const uint8_t *body, size_t length) {
  if (!frame.empty())
    return fail("second frame");
  if (length < 6)
    return fail("frame header is cut off");
  if (body[0] != 8)
    return fail("unsupported precision of " + std::to_string(body[0]) +
                " bits");

  info.height = util::readBE16(body + 1);
  info.width = util::readBE16(body + 3);
  info.components = body[5];
  info.progressive = marker == 0xc2;
  baseline = marker == 0xc0;

  if (info.components != 1 && info.components != 3 && info.components != 4)
    return fail("unsupported number of components " +
                std::to_string(info.components));
  if (length != 6 + 3u * info.components)
    return fail("frame header has the wrong length");
  // A height of 0 means that a DNL marker gives it later.
  if (!isImageSizeAllowed(info.width, info.height, 4, /*deep=*/false))
    return fail("image of " + std::to_string(info.width) + "x" +
                std::to_string(info.height) + " pixels is empty or too large");

  for (unsigned i = 0; i < info.components; ++i) {
    const uint8_t *entry = body + 6 + i * 3;
    const unsigned horizontal = entry[1] >> 4, vertical = entry[1] & 15;

    if (horizontal < 1 || horizontal > 4 || vertical < 1 || vertical > 4 ||
        entry[2] > 3)
      return fail("invalid component in the frame header");

    for (const Component &component : frame)
      if (component.id == entry[0])
        return fail("two components with the same id");

    frame.push_back({entry[0], entry[2], false});
  }

  return true;
}

bool Parser::readQuantization(const uint8_t *body, size_t length) {
  size_t i = 0;

  do {
    if (i >= length)
      return fail("invalid quantization table");

    const unsigned precision = body[i] >> 4, id = body[i] & 15;
    const size_t bytes = precision ? 128 : 64;

    if (precision > 1 || id > 3 || bytes > length - i - 1)
      return fail("invalid quantization table");

    for (size_t k = 0; k < 64; ++k)
      if (!(precision ? util::readBE16(body + i + 1 + k * 2) : body[i + 1 + k]))
        return fail("quantization table with a value of 0");

    quantizationTables |= 1u << id;
    wideTables = (wideTables & ~(1u << id)) | precision << id;
    i += 1 + bytes;
  } while (i < length);

  return true;
}

bool Parser::readHuffman(const uint8_t *body, size_t length) {
  size_t i = 0;

  do {
    if (length - i < 17)
      return fail("invalid Huffman table");

    const unsigned type = body[i] >> 4, id = body[i] & 15;
    unsigned codes = 0, total = 0;

    for (unsigned bits = 1; bits <= 16; ++bits) {
      const unsigned count = body[i + bits];
      codes = (codes << 1) + count;
      total += count;

      // The code of only 1 bits is reserved.
      if (codes >= (1u << bits))
        return fail("invalid Huffman table");
    }

    if (type > 1 || id > 3 || total > 256 || total > length - i - 17)
      return fail("invalid Huffman table");

    // An empty table is as good as none.
    unsigned &tables = type ? acTables : dcTables;
    tables = (tables & ~(1u << id)) | (total ? 1u << id : 0);
    i += 17 + total;
  } while (i < length);

  return true;
}

bool Parser::readProfile(const uint8_t *body, size_t length) {
  if (length < 14)
    return fail("invalid profile segment");

  const unsigned number = body[12], count = body[13];

  if (!number || number > count ||
      (!profile.empty() && count != profile.size()))
    return fail("invalid profile segment");

  if (profile.empty()) {
    profile.resize(count);
    profileSeen.resize(count);
  }

  if (profileSeen[number - 1])
    return fail("repeated profile segment");

  profileSeen[number - 1] = true;
  profile[number - 1].assign(body + 14, body + length);
  return true;
}

bool Parser::readScan(const uint8_t *body, size_t length) {
  if (frame.empty())
    return fail("scan before the frame");
  if (length < 1 || body[0] < 1 || body[0] > frame.size() ||
      length != 4 + 2u * body[0])
    return fail("invalid scan header");

  const unsigned count = body[0];
  const unsigned start = body[1 + 2 * count], end = body[2 + 2 * count];
  const unsigned high = body[3 + 2 * count] >> 4;
  const unsigned low = body[3 + 2 * count] & 15;

  if (info.progressive
          ? end > 63 || start > end || (start == 0 && end != 0) ||
                (start != 0 && count != 1) || high > 13 || low > 13 ||
                (high != 0 && low != high - 1)
          : start != 0 || end != 63 || high != 0 || low != 0)
    return fail("invalid scan header");

  unsigned used = 0; // one bit for each component of the frame

  for (unsigned i = 0; i < count; ++i) {
    const uint8_t id = body[1 + 2 * i];
    const unsigned dc = body[2 + 2 * i] >> 4, ac = body[2 + 2 * i] & 15;
    size_t index = 0;

    while (index < frame.size() && frame[index].id != id)
      ++index;

    if (index == frame.size())
      return fail("scan of an unknown component");

    Component *found = &frame[index];

    if (used & (1u << index))
      return fail("scan names a component twice");

    used |= 1u << index;

    if (!info.progressive) {
      if (found->coded)
        return fail("two scans of one component");
      found->coded = true;
    } else if (start == 0 && high == 0) {
      found->coded = true;
    }
    if (!(quantizationTables & (1u << found->quantizationTable)))
      return fail("missing quantization table");
    if (baseline && (wideTables & (1u << found->quantizationTable)))
      return fail("baseline frame with a 16-bit quantization table");
    // A refinement of the DC values uses no table.
    if ((start == 0 && high == 0 && (dc > 3 || !(dcTables & (1u << dc)))) ||
        (end != 0 && (ac > 3 || !(acTables & (1u << ac)))))
      return fail("missing Huffman table");
  }

  ++scans;
  return true;
}

// Moves 'at' to the next marker that is not part of the entropy coded data.
bool Parser::skipEntropy() {
  bool hasData = false;

  while (at < size) {
    const void *found = std::memchr(data + at, 0xff, size - at);

    if (!found)
      break;

    const size_t position = static_cast<const uint8_t *>(found) - data;
    hasData = hasData || position > at;
    at = position;
    size_t next = at + 1;

    while (next < size && data[next] == 0xff)
      ++next;

    if (next >= size)
      break;

    const uint8_t code = data[next];

    // A stuffed 0xff or a restart marker.
    if (code != 0 && (code < 0xd0 || code > 0xd7)) {
      if (!hasData)
        return fail("scan without image data");
      return true;
    }

    hasData = hasData || code == 0;

    at = next + 1;
  }

  return fail("cut off in the image data");
}

bool Parser::run() {
  if (size < 2 || data[0] != 0xff || data[1] != 0xd8)
    return fail("not a JPEG file");

  for (;;) {
    if (at >= size || data[at] != 0xff)
      return fail(at >= size ? "cut off before the end of the image"
                             : "bytes between the segments");

    while (at < size && data[at] == 0xff)
      ++at;

    if (at >= size)
      return fail("cut off before the end of the image");

    const uint8_t marker = data[at++];

    if (marker == 0xd9)
      break;

    // The markers without a length (TEM, RSTn, SOI) and the reserved 0.
    if (marker <= 0x01 || (marker >= 0xd0 && marker <= 0xd8))
      return fail("unexpected marker " + std::to_string(marker));
    if (size - at < 2)
      return fail("cut off before the end of the image");

    const size_t length = util::readBE16(data + at);

    if (length < 2 || length > size - at)
      return fail("segment is longer than the file or too short");

    const uint8_t *body = data + at + 2;
    const size_t bodySize = length - 2;
    at += length;

    if (marker == 0xc0 || marker == 0xc1 || marker == 0xc2) {
      if (!readFrame(marker, body, bodySize))
        return false;
    } else if (marker == 0xc4) {
      if (!readHuffman(body, bodySize))
        return false;
    } else if (marker >= 0xc3 && marker <= 0xcf) {
      return fail("unsupported JPEG coding (marker " + std::to_string(marker) +
                  ": lossless, hierarchical or arithmetic)");
    } else if (marker == 0xdb) {
      if (!readQuantization(body, bodySize))
        return false;
    } else if (marker == 0xda) {
      if (!readScan(body, bodySize) || !skipEntropy())
        return false;
    } else if (marker == 0xdc || marker == 0xde || marker == 0xdf) {
      return fail("unsupported marker " + std::to_string(marker));
    } else if (marker == 0xdd) {
      if (bodySize != 2)
        return fail("invalid restart interval");
    } else if (marker == 0xe1 && bodySize >= 6 &&
               std::memcmp(body, "Exif\0\0", 6) == 0) {
      if (exif)
        return fail("second Exif segment");

      exif = true;

      if (!readExifOrientation(body + 6, bodySize - 6, info.orientation))
        return fail("damaged Exif data");
    } else if (marker == 0xe2 && bodySize >= 12 &&
               std::memcmp(body, "ICC_PROFILE\0", 12) == 0) {
      if (!readProfile(body, bodySize))
        return false;
    } else if (marker == 0xee && bodySize >= 12 &&
               std::memcmp(body, "Adobe", 5) == 0) {
      info.adobeTransform = body[11];
    }
  }

  if (!scans)
    return fail("no image data");

  for (const Component &component : frame)
    if (!component.coded)
      return fail("component without a scan");

  for (size_t i = 0; i < profile.size(); ++i) {
    if (!profileSeen[i])
      return fail("missing profile segment");
    info.icc.insert(info.icc.end(), profile[i].begin(), profile[i].end());
  }

  info.trailing = size - at;
  return true;
}

} // unnamed namespace

bool readJpegInfo(const uint8_t *data, size_t size, JpegInfo &info,
                  std::string &error) {
  info = JpegInfo();
  return Parser(data, size, info, error).run();
}

} // namespace image
