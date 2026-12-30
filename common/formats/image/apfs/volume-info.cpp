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

#include "common/formats/image/apfs/volume-info.h"

#include <algorithm>
#include <cstring>

#include "common/base/util/bytes.h"
#include "common/formats/image/apfs/object.h"

namespace image {
namespace apfs {

namespace {

const size_t SuperblockSize = 1056;
const size_t NameOffset = 704;
const size_t NameSize = 256;

const uint64_t FlagUnencrypted = 0x01;

enum IncompatibleFeature {
  FEATURE_CASE_INSENSITIVE = 0x01,
  FEATURE_DATALESS_SNAPSHOTS = 0x02,
  FEATURE_ENCRYPTION_ROLLED = 0x04,
  FEATURE_NORMALIZATION_INSENSITIVE = 0x08,
  FEATURE_INCOMPLETE_RESTORE = 0x10,
  FEATURE_SEALED = 0x20
};

const uint64_t SupportedFeatures =
    FEATURE_CASE_INSENSITIVE | FEATURE_DATALESS_SNAPSHOTS |
    FEATURE_ENCRYPTION_ROLLED | FEATURE_NORMALIZATION_INSENSITIVE |
    FEATURE_SEALED;

std::string hexNumber(uint64_t number) {
  uint8_t bytes[8];
  util::writeBE64(bytes, number);
  const std::string digits = util::toHex(bytes, sizeof(bytes));
  return "0x" + digits.substr(std::min<size_t>(digits.find_first_not_of('0'),
                                               digits.size() - 1));
}

// Why the volume cannot be read, or "".
std::string findUnsupported(const VolumeInfo &info, uint64_t features,
                            uint64_t encryptionState) {
  if (info.encrypted)
    return "the volume is encrypted";

  if (encryptionState != 0)
    return "the encryption of the volume is being changed";

  if ((features & FEATURE_INCOMPLETE_RESTORE) != 0)
    return "the volume was not restored completely";

  if ((features & ~SupportedFeatures) != 0)
    return "the volume has unknown incompatible features (" +
           hexNumber(features & ~SupportedFeatures) + ")";

  if (info.revertTransaction != 0 || info.revertSuperblock != 0)
    return "the volume is to be reverted to a snapshot";

  if (info.rootTransaction != 0)
    return "the volume uses the files of a snapshot";

  return "";
}

} // unnamed namespace

bool parseVolumeInfo(const std::vector<uint8_t> &superblock, uint32_t index,
                     VolumeInfo &info, std::string &error) {
  info = VolumeInfo();
  const uint8_t *data = superblock.data();

  if (superblock.size() < SuperblockSize || memcmp(data + 32, "APSB", 4) != 0) {
    error = "it is not a volume superblock";
    return false;
  }

  if (util::readLE32(data + 36) != index) {
    error = "it belongs to another place in the list of volumes";
    return false;
  }

  const uint64_t features = util::readLE64(data + 56);
  info.index = index;
  info.id = parseObjectHeader(data).id;
  info.allocatedBlocks = util::readLE64(data + 88);
  info.mapBlock = util::readLE64(data + 128);
  info.rootType = util::readLE32(data + 116);
  info.rootId = util::readLE64(data + 136);
  info.revertTransaction = util::readLE64(data + 160);
  info.revertSuperblock = util::readLE64(data + 168);
  info.files = util::readLE64(data + 184);
  info.directories = util::readLE64(data + 192);
  info.symlinks = util::readLE64(data + 200);
  info.others = util::readLE64(data + 208);
  info.snapshots = util::readLE64(data + 216);
  memcpy(info.uuid, data + 240, sizeof(info.uuid));
  info.modified = util::readLE64(data + 256);
  info.encrypted = (util::readLE64(data + 264) & FlagUnencrypted) == 0;
  info.role = util::readLE16(data + 964);
  info.rootTransaction = util::readLE64(data + 968);
  info.integrityId = util::readLE64(data + 1024);
  info.extentTreeId = util::readLE64(data + 1032);
  info.extentTreeType = util::readLE32(data + 1040);

  info.caseSensitive = (features & FEATURE_CASE_INSENSITIVE) == 0;
  // The reference does not say when the keys have a hash. Every image that was
  // seen has one of these features and the hash.
  info.hashedNames = (features & (FEATURE_CASE_INSENSITIVE |
                                  FEATURE_NORMALIZATION_INSENSITIVE)) != 0;
  info.sealed = (features & FEATURE_SEALED) != 0;

  const uint8_t *name = data + NameOffset;
  const uint8_t *end = std::find(name, name + NameSize, 0);

  if (end == name + NameSize) {
    error = "its name has no end";
    return false;
  }

  info.name.assign(name, end);

  if (info.sealed != (info.integrityId != 0) ||
      info.sealed != (info.extentTreeId != 0)) {
    error = "it is sealed only in part";
    return false;
  }

  info.unsupported =
      findUnsupported(info, features, util::readLE64(data + 976));
  return true;
}

std::string volumeRoleName(uint32_t role) {
  static const struct {
    uint32_t role;
    const char *name;
  } Names[] = {{0, ""},
               {0x01, "System"},
               {0x02, "User"},
               {0x04, "Recovery"},
               {0x08, "VM"},
               {0x10, "Preboot"},
               {0x20, "Installer"},
               {1 << 6, "Data"},
               {2 << 6, "Baseband"},
               {3 << 6, "Update"},
               {4 << 6, "xART"},
               {5 << 6, "Hardware"},
               {6 << 6, "Backup"},
               {7 << 6, "Sidecar"},
               {9 << 6, "Enterprise"},
               {11 << 6, "Prelogin"}};

  for (const auto &entry : Names) {
    if (entry.role == role)
      return entry.name;
  }

  return hexNumber(role);
}

} // namespace apfs
} // namespace image
