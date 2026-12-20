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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_AEA_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_AEA_H

// Apple Encrypted Archive (.aea), the container of the Xcode releases after
// 27.3: the payload (an Apple Archive, see aar.h) cut into segments that are
// compressed on their own, like the chunks of pbzx. Only profile 0 is read
// (signed, not encrypted). All numbers are little-endian. The layout:
//
//   "AEA1", u24 profile, u8 scrypt strength, u32 auth data size, the auth data
//   128 bytes: the signature (a DER ECDSA signature with zero padding)
//   96 bytes: not used by this reader
//   48 bytes: the root header (AeaInfo), 32 bytes: its MAC
//   the clusters until the end of the file
//
// A cluster holds 'segmentsPerCluster' segments. Its table always has that
// many slots, also in the last cluster, whose unused slots are zero:
//
//   slots * (u32 size, u32 stored size, 32 bytes SHA-256 of the decoded data)
//   (slots + 1) * 32 bytes of MACs
//   the stored segments of the cluster
//
// The MACs and the signature need keys that are not in the file, so they are
// not checked. The SHA-256 of each segment is, which finds damaged data but
// is not authenticated. The payload of a segment is the xz stream (no check
// field) that the writer produces, or the bytes as they are if the stored
// size equals the size, which is what the writer does for data that does not
// compress. A file whose compression field says LZFSE has LZFSE buffers
// instead of the xz streams; they need the LZFSE library
// (compress/lzfse.h), and without it the file is refused when it is listed.
// Segments can be listed without decoding any of them, and each can be
// decoded alone.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"

namespace archive {

// The sizes of a segment in the root header and the number of slots of a
// cluster that are accepted (the Xcode files have 16 MiB and 256).
const uint32_t AeaMaxSegmentSize = 1u << 30;
const uint32_t AeaMaxSegmentsPerCluster = 1u << 16;

// The values of the compression and checksum fields that are read. The
// other compressions of the format are '0' (none), '4' (LZ4), 'b' (LZBITMAP)
// and 'z' (zlib).
const uint8_t AeaCompressionXz = 'x';
const uint8_t AeaCompressionLzfse = 'e';
const uint8_t AeaChecksumSha256 = 2;

struct AeaInfo {
  AeaInfo()
      : scryptStrength(0), compression(AeaCompressionXz),
        unsupportedCompression(false), payloadSize(0),
        containerSize(0), segmentSize(0), segmentsPerCluster(0) {}

  uint8_t scryptStrength;
  uint8_t compression;    // One of the AeaCompression constants
  // Set on failure if the compression is unavailable.
  bool unsupportedCompression;
  uint64_t payloadSize;   // the bytes after decoding all segments
  uint64_t containerSize; // of the file; equal to the size of the source
  uint32_t segmentSize;   // the size after decoding, but for the last segment
  uint32_t segmentsPerCluster;
};

struct AeaSegment {
  AeaSegment()
      : offset(0), storedSize(0), size(0), start(0), raw(false),
        compression(AeaCompressionXz) {
    for (size_t i = 0; i < sizeof(checksum); i++)
      checksum[i] = 0;
  }

  uint64_t offset;     // of the stored bytes in the source
  uint64_t storedSize; // the length of the stored bytes
  uint64_t size;       // the length after decoding
  uint64_t start;      // the position of the decoded bytes in the payload
  bool raw;            // the stored bytes are the data
  uint8_t compression; // of the stored bytes if they are not raw
  uint8_t checksum[32]; // SHA-256 of the decoded bytes
};

// Reads the headers and the tables of all clusters, and nothing else. Fails
// if the file is not an AEA of profile 0 with xz (or LZFSE, if the library is
// there) and SHA-256, if a size is
// not what the root header says (every segment has 'segmentSize' bytes but
// the last), if a table or a segment is not inside the file, if the segments
// do not end where the file ends, or if an unused slot is not zero. Bytes
// after the end of the file that the root header gives are ignored.
bool listAeaSegments(const Source &source, AeaInfo &info,
                     std::vector<AeaSegment> &segments, std::string &error);

// Decodes one segment. 'stored' holds segment.storedSize bytes and 'out' has
// room for segment.size bytes. Fails if the data is corrupt, does not decode
// to exactly segment.size bytes or, with 'verify', if its SHA-256 is not the
// one of the table. It can be called by several threads at once.
bool decodeAeaSegment(const AeaSegment &segment, const uint8_t *stored,
                      uint8_t *out, bool verify, std::string &error);

// Compares the SHA-256 of the 'segment.size' decoded bytes with the table.
bool checkAeaSegment(const AeaSegment &segment, const uint8_t *decoded);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_AEA_H
