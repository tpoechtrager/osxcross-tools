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

#include "common/formats/archive/aea.h"

#include <cstring>

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/aea-signature.h"
#include "common/formats/compress/lzfse.h"
#include "common/formats/compress/xz.h"
#include "common/formats/compress/zlib.h"

namespace archive {

namespace {

const size_t PrefixSize = 12;       // magic, profile, strength, auth size
const size_t SignatureSize = 128;   // measured for profile 0
const size_t KeyBlockSize = 96;     // key, salt and root MAC
const size_t RootHeaderSize = 48;
const size_t MacSize = 32;
const size_t SlotSize = 40;         // two u32 and the SHA-256
const uint32_t MaxAuthDataSize = 1u << 20;

// What a cluster with 'slots' slots occupies in front of its segments.
uint64_t tableSize(uint64_t slots) {
  return slots * SlotSize + (slots + 1) * MacSize;
}

bool readTables(const Source &source, AeaInfo &info,
                std::vector<AeaSegment> &segments, std::string &error,
                const AeaTrust *trust, std::string &description) {
  AeaVerifier verifier;
  uint8_t prefix[PrefixSize];
  uint8_t root[RootHeaderSize];
  const uint64_t fileSize = source.size();
  info = AeaInfo();
  segments.clear();

  if (fileSize < PrefixSize) {
    error = "too short for an AEA file";
    return false;
  }

  if (!source.read(0, prefix, sizeof(prefix), error))
    return false;

  if (memcmp(prefix, "AEA1", 4) != 0) {
    error = "not an AEA file";
    return false;
  }

  const uint32_t profile =
      prefix[4] | static_cast<uint32_t>(prefix[5]) << 8 |
      static_cast<uint32_t>(prefix[6]) << 16;
  const uint32_t authSize = util::readLE32(prefix + 8);
  info.scryptStrength = prefix[7];

  if (profile != 0) {
    error = "unsupported AEA profile " + std::to_string(profile) +
            " (only profile 0, signed and not encrypted, is read)";
    return false;
  }

  if (authSize > MaxAuthDataSize) {
    error = "the authentication data of the AEA file is too large";
    return false;
  }

  const uint64_t rootAt = PrefixSize + authSize + SignatureSize + KeyBlockSize;
  const uint64_t firstCluster = rootAt + RootHeaderSize + MacSize;

  if (fileSize < firstCluster) {
    error = "the headers of the AEA file are cut off";
    return false;
  }

  if (!source.read(rootAt, root, sizeof(root), error))
    return false;

  if (trust && !verifier.begin(source, prefix, root, *trust, description,
                               error))
    return false;

  info.payloadSize = util::readLE64(root);
  info.containerSize = util::readLE64(root + 8);
  info.segmentSize = util::readLE32(root + 16);
  info.segmentsPerCluster = util::readLE32(root + 20);

  if (root[24] == AeaCompressionLzfse && !compress::lzfseAvailable()) {
    info.unsupportedCompression = true;
    error = std::string("the AEA file is compressed with LZFSE: ") +
            compress::lzfseUnavailableReason();
    return false;
  }

  if (root[24] != AeaCompressionXz && root[24] != AeaCompressionLzfse &&
      root[24] != AeaCompressionZlib) {
    info.unsupportedCompression = true;
    error = "unsupported compression of the AEA file (" +
            std::to_string(root[24]) + ")";
    return false;
  }

  info.compression = root[24];

  if (root[25] != AeaChecksumSha256) {
    error = "unsupported checksum of the AEA file (" +
            std::to_string(root[25]) + ")";
    return false;
  }

  if (info.segmentSize == 0 || info.segmentSize > AeaMaxSegmentSize ||
      info.segmentsPerCluster == 0 ||
      info.segmentsPerCluster > AeaMaxSegmentsPerCluster) {
    error = "invalid segment size or number of segments in the AEA file";
    return false;
  }

  if (info.containerSize < firstCluster) {
    error = "invalid size in the root header of the AEA file";
    return false;
  }

  if (info.containerSize > fileSize) {
    error = "the AEA file is cut off";
    return false;
  }

  if (trust && info.containerSize != fileSize) {
    error = "trailing data after the signed AEA file";
    return false;
  }

  const uint64_t slots = info.segmentsPerCluster;
  const uint64_t count =
      info.payloadSize / info.segmentSize +
      (info.payloadSize % info.segmentSize != 0 ? 1 : 0);
  uint64_t position = firstCluster;
  uint64_t left = count;
  uint64_t start = 0;
  std::vector<uint8_t> table;

  while (left != 0) {
    const uint64_t used = left < slots ? left : slots;
    const uint64_t headers = tableSize(slots);

    if (headers > info.containerSize - position) {
      error = "an AEA cluster table is cut off";
      segments.clear();
      return false;
    }

    table.resize(static_cast<size_t>(slots * SlotSize));

    if (!source.read(position, table.data(), table.size(), error)) {
      segments.clear();
      return false;
    }

    if (trust && !verifier.cluster(source, position + table.size(), table,
                                   static_cast<size_t>(slots), error)) {
      segments.clear();
      return false;
    }

    uint64_t dataAt = position + headers;

    for (uint64_t i = 0; i < slots; i++) {
      const uint8_t *slot = table.data() + i * SlotSize;
      const uint32_t size = util::readLE32(slot);
      const uint32_t storedSize = util::readLE32(slot + 4);

      if (i >= used) {
        // The sizes and the checksum.
        static const uint8_t Unused[SlotSize] = {};

        if (memcmp(slot, Unused, sizeof(Unused)) != 0) {
          error = "an unused slot of an AEA cluster is not empty";
          segments.clear();
          return false;
        }

        continue;
      }

      const uint64_t index = count - left + i;
      const uint64_t wanted =
          index + 1 == count
              ? info.payloadSize - index * info.segmentSize
              : info.segmentSize;

      if (size != wanted || storedSize == 0) {
        error = "invalid size of segment " + std::to_string(index) +
                " in the AEA file";
        segments.clear();
        return false;
      }

      if (storedSize > info.containerSize - dataAt) {
        error = "segment " + std::to_string(index) +
                " is not inside the AEA file";
        segments.clear();
        return false;
      }

      AeaSegment segment;
      segment.offset = dataAt;
      segment.storedSize = storedSize;
      segment.size = size;
      segment.start = start;
      segment.raw = storedSize == size;
      segment.compression = info.compression;
      memcpy(segment.checksum, slot + 8, sizeof(segment.checksum));

      if (trust)
        verifier.setMac(static_cast<uint32_t>(i), segment);

      segments.push_back(segment);
      dataAt += storedSize;
      start += size;
    }

    position = dataAt;
    left -= used;
  }

  if (position != info.containerSize) {
    error = "the segments do not end where the AEA file ends";
    segments.clear();
    return false;
  }

  return true;
}

} // unnamed namespace

bool listAeaSegments(const Source &source, AeaInfo &info,
                     std::vector<AeaSegment> &segments, std::string &error,
                     std::string *signature) {
  if (signature)
    return listSignedAeaSegments(source, info, segments, error, *signature,
                                 getAppleAeaTrust());

  std::string unused;
  return readTables(source, info, segments, error, nullptr, unused);
}

bool listSignedAeaSegments(const Source &source, AeaInfo &info,
                           std::vector<AeaSegment> &segments,
                           std::string &error, std::string &signature,
                           const AeaTrust &trust) {
  signature.clear();
  std::string description;

  if (!readTables(source, info, segments, error, &trust, description))
    return false;

  signature = description;
  return true;
}

bool checkAeaSegment(const AeaSegment &segment, const uint8_t *decoded) {
  const crypto::Bytes digest = crypto::hash(
      crypto::SHA256, decoded, static_cast<size_t>(segment.size));
  return digest.size() == sizeof(segment.checksum) &&
         memcmp(digest.data(), segment.checksum, digest.size()) == 0;
}

bool decodeAeaSegment(const AeaSegment &segment, const uint8_t *stored,
                      uint8_t *out, bool verify, std::string &error) {
  if (!checkAeaMac(segment, stored)) {
    error = "wrong AEA segment MAC";
    return false;
  }

  if (segment.raw) {
    memcpy(out, stored, static_cast<size_t>(segment.size));
  } else {
    size_t written = 0;

    if (segment.compression == AeaCompressionLzfse) {
      // One byte of room tells data that is too long from data that fits.
      std::vector<uint8_t> room(static_cast<size_t>(segment.size) + 1);

      if (!compress::decodeLzfse(stored,
                                 static_cast<size_t>(segment.storedSize),
                                 room.data(), room.size(), written, error))
        return false;

      if (written != segment.size) {
        error = "an AEA segment decodes to another size than its table says";
        return false;
      }

      memcpy(out, room.data(), static_cast<size_t>(segment.size));
    } else if (segment.compression == AeaCompressionZlib) {
      if (compress::decodeZlib(stored, static_cast<size_t>(segment.storedSize),
                               out, static_cast<size_t>(segment.size), written,
                               error) != compress::ZLIB_OK)
        return false;
    } else if (!compress::decodeXz(stored,
                                   static_cast<size_t>(segment.storedSize),
                                   out, static_cast<size_t>(segment.size),
                                   written, error)) {
      return false;
    }

    if (written != segment.size) {
      error = "an AEA segment decodes to fewer bytes than its table says";
      return false;
    }
  }

  if (verify && !checkAeaSegment(segment, out)) {
    error = "the SHA-256 of an AEA segment is wrong";
    return false;
  }

  return true;
}

} // namespace archive
