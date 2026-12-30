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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_VOLUME_INFO_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_VOLUME_INFO_H

// The superblock of a volume of an APFS container.

#include <cstdint>
#include <string>
#include <vector>

namespace image {
namespace apfs {

struct VolumeInfo {
  VolumeInfo()
      : index(0), id(0), role(0), caseSensitive(false), hashedNames(false),
        encrypted(false), sealed(false), files(0), directories(0), symlinks(0),
        others(0), snapshots(0), allocatedBlocks(0), modified(0),
        revertTransaction(0), revertSuperblock(0), rootTransaction(0),
        mapBlock(0), rootType(0), rootId(0), integrityId(0), extentTreeType(0),
        extentTreeId(0) {}

  // Why the volume cannot be read, or empty if it can: it is encrypted, it is
  // to be reverted to a snapshot, or it has a feature that is not supported.
  // The other fields are valid in both cases.
  std::string unsupported;

  uint32_t index; // the place in the list of the container, from 0
  uint64_t id;
  // As stored, without a check: it can have any bytes but NUL.
  std::string name;
  uint32_t role;
  bool caseSensitive;
  // The keys of the directory entries have a hash (KEY_RECORD_HASHED).
  bool hashedNames;
  bool encrypted;
  bool sealed; // see FileSystem::seal() for whether the seal is broken
  uint8_t uuid[16];

  // What the superblock says; nothing checks these numbers.
  uint64_t files;
  uint64_t directories;
  uint64_t symlinks;
  uint64_t others;
  uint64_t snapshots;
  uint64_t allocatedBlocks; // of the container that the volume uses
  uint64_t modified; // nanoseconds since 1970

  // Not 0 if the next mount reverts the volume to a snapshot, or uses the
  // files of a snapshot.
  uint64_t revertTransaction;
  uint64_t revertSuperblock;
  uint64_t rootTransaction;

  // For FileSystem.
  uint64_t mapBlock;
  uint32_t rootType;
  uint64_t rootId;
  uint64_t integrityId;
  uint32_t extentTreeType;
  uint64_t extentTreeId;
};

// Reads a volume superblock whose object header was checked. 'index' is its
// place in the container.
bool parseVolumeInfo(const std::vector<uint8_t> &superblock, uint32_t index,
                     VolumeInfo &info, std::string &error);

// "System", "Data", "Preboot" and so on, "" for a volume without a role, or
// the number of a role that is not known.
std::string volumeRoleName(uint32_t role);

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_VOLUME_INFO_H
