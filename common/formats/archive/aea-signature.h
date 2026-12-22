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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_AEA_SIGNATURE_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_AEA_SIGNATURE_H

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/formats/archive/aea.h"

namespace archive {

// The trust anchor and intermediate SHA-256 for a profile 0 file.
struct AeaTrust {
  util::Bytes root;
  std::string intermediate;
  int64_t time; // current time in seconds since 1970
};

// Apple's platform signing CA under Apple Root CA - G3, at the current time.
AeaTrust getAppleAeaTrust();

// Reads the same tables as listAeaSegments with an explicit trust anchor.
// Returns the certificate description only after all header MACs pass.
bool listSignedAeaSegments(const Source &source, AeaInfo &info,
                           std::vector<AeaSegment> &segments,
                           std::string &error, std::string &signature,
                           const AeaTrust &trust);

// State of the chain of MACs during one pass over the headers. The reader
// authenticates the same buffers from which it takes the segment sizes.
class AeaVerifier {
public:
  // 'prefix' and 'root' are the 12 and 48 bytes of the respective headers.
  bool begin(const Source &source, const uint8_t *prefix, const uint8_t *root,
             const AeaTrust &trust, std::string &description,
             std::string &error);

  // Reads the MACs at 'offset' and checks them together with 'table'.
  bool cluster(const Source &source, uint64_t offset, const util::Bytes &table,
               size_t slots, std::string &error);

  // Sets the key and expected MAC for a used slot of the current cluster.
  void setMac(uint32_t slot, AeaSegment &segment) const;

private:
  uint64_t index = 0;
  util::Bytes mainKey, clusterKey, nextMac, macs;
};

// Checks a segment's stored bytes if the reader requested authentication.
bool checkAeaMac(const AeaSegment &segment, const uint8_t *stored);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_AEA_SIGNATURE_H
