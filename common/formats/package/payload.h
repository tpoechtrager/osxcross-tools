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

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_PAYLOAD_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_PAYLOAD_H

// The payload of a package: the cpio archive of a collected folder, as
// pkgbuild writes it, and what the Bom and PackageInfo say of it.

#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/archive/bom.h"
#include "common/formats/compress/sink.h"
#include "common/formats/package/tree.h"

namespace package {

// Whose the entries are on the installed system, as --ownership of pkgbuild.
enum Ownership {
  OWNERSHIP_RECOMMENDED,   // all 0:0
  OWNERSHIP_PRESERVE,      // the owners of the files
  OWNERSHIP_PRESERVE_OTHER // the files of 'userId' 0:0, the others as they are
};

struct PayloadSettings {
  PayloadSettings()
      : ownership(OWNERSHIP_RECOMMENDED), userId(0), maxTime(INT64_MAX),
        largePayload(false), segmentSize(uint64_t(1) << 30) {}

  Ownership ownership;
  uint32_t userId; // of who packs, for OWNERSHIP_PRESERVE_OTHER
  int64_t maxTime; // later modification times are cut to this
  // As --large-payload: a file of 8 * segmentSize bytes or more becomes
  // several cpio entries of the same name with segmentSize bytes each.
  bool largePayload;
  uint64_t segmentSize; // 1 GiB, smaller only in tests
};

struct PayloadContents {
  PayloadContents() : numberOfFiles(0), installKBytes(0) {}

  std::vector<archive::BomEntry> bom;
  std::vector<archive::BomTotal> totals; // of the Bom
  uint64_t numberOfFiles;
  uint64_t installKBytes;
};

// The settings for who packs now. With SOURCE_DATE_EPOCH, modification times
// after 'signingTime' are cut to it.
PayloadSettings makePayloadSettings(Ownership ownership, int64_t signingTime);

// The TreeRules::accept of a payload: regular files of a name that starts
// with "._" and sockets are left out with a warning, as Apple's pkgbuild
// leaves them out, and FIFOs and devices are refused.
Decision acceptPayloadEntry(const Tree &tree, const Entry &entry,
                            std::string &reason);

// Writes the cpio archive of 'tree' (collectTree() or collectComponentTree(),
// which count differently) into 'output', uncompressed, and reads
// each file once. The extended attributes of an entry below the root become a
// "._" entry behind it, behind its contents for a directory; where the system
// has no attributes, there are none. The archive and the Bom do not depend on
// the order of the names on the disk. Fails before the first byte for what
// the formats cannot hold.
bool writePayload(const Tree &tree, const PayloadSettings &settings,
                  compress::Sink &output, PayloadContents &contents,
                  std::string &error);

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_PAYLOAD_H
