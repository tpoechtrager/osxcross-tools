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
 *  exception for OpenSSL; see hdiutil/COPYING.                       *
 ***********************************************************************/

#include "create/create.h"

#include <algorithm>
#include <cerrno>
#include <cstring>

#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"
#include "common/base/util/civil-time.h"
#include "common/base/util/signing-time.h"
#include "common/crypto/crypto.h"
#include "common/formats/image/apfs/apfs-writer.h"
#include "common/formats/image/apfs/volume-writer.h"
#include "common/formats/image/hfsplus-writer.h"
#include "common/formats/image/udif-writer.h"
#include "create/image-output.h"
#include "source/collector.h"

namespace create {

namespace {

const unsigned MaxThreads = 16;

// The values that tell the volume, the disk and the partition of one image
// from those of others. They are random, or with SOURCE_DATE_EPOCH derived
// from the name, the time and the metadata of the sources, not from the
// contents of the files.
class Ids {
public:
  Ids() : derived(false) {}

  void derive(const std::vector<image::VolumeInputEntry> &entries,
              int64_t time) {
    derived = true;
    const std::unique_ptr<crypto::Hasher> hasher = createHasher();
    std::vector<uint8_t> bytes;
    util::appendBE64(bytes, static_cast<uint64_t>(time));

    for (const image::VolumeInputEntry &entry : entries) {
      bytes.insert(bytes.end(), entry.name.begin(), entry.name.end());
      bytes.push_back(0);
      bytes.insert(bytes.end(), entry.target.begin(), entry.target.end());
      bytes.push_back(0);
      util::appendBE64(bytes, entry.parent);
      util::appendBE32(bytes, entry.type);
      util::appendBE32(bytes, entry.mode);
      util::appendBE32(bytes, entry.uid);
      util::appendBE32(bytes, entry.gid);
      util::appendBE64(bytes,
                       static_cast<uint64_t>(entry.modificationTime));
      util::appendBE32(bytes, entry.modificationNanoseconds);
      util::appendBE64(bytes, entry.data ? entry.data->size() : 0);
      util::appendBE64(bytes, entry.hardLinkOf);

      for (const image::VolumeInputAttribute &attribute : entry.attributes) {
        bytes.insert(bytes.end(), attribute.name.begin(),
                     attribute.name.end());
        bytes.push_back(0);
        util::appendBE64(bytes, attribute.value->size());
      }

      hasher->update(bytes.data(), bytes.size());
      bytes.clear();
    }

    seed = finish(*hasher);
  }

  // 'size' bytes (at most 32) for 'purpose'.
  bool get(const char *purpose, uint8_t *out, size_t size,
           std::string &error) const {
    if (!derived) {
      if (platform::getRandomBytes(out, size))
        return true;

      error = "cannot get random bytes";
      return false;
    }

    const std::unique_ptr<crypto::Hasher> hasher = createHasher();
    hasher->update(seed.data(), seed.size());
    hasher->update(reinterpret_cast<const uint8_t *>(purpose),
                   strlen(purpose));
    memcpy(out, finish(*hasher).data(), size);
    return true;
  }

private:
  static std::unique_ptr<crypto::Hasher> createHasher() {
    return crypto::getBackend().createHasher(crypto::SHA256);
  }

  static std::vector<uint8_t> finish(crypto::Hasher &hasher) {
    std::vector<uint8_t> digest(crypto::getDigestSize(crypto::SHA256));
    hasher.finish(digest.data());
    return digest;
  }

  bool derived;
  std::vector<uint8_t> seed;
};

// The progress of -puppetstrings, one line for each percent.
class Progress {
public:
  explicit Progress(std::ostream &out) : out(out), last(-1) {}

  void report(uint64_t done, uint64_t total) {
    const int percent = static_cast<int>(100.0 * done / total);

    if (percent == last)
      return;

    last = percent;
    out << "PERCENT:" << std::to_string(100.0 * done / total) << std::endl;
  }

private:
  std::ostream &out;
  int last;
};

class Creation {
public:
  Creation(const Options &options, std::ostream &out, std::string &error)
      : options(options), out(out), error(error), time(0) {}

  bool run() {
#ifdef _WIN32
    error = "creating disk images is not supported on Windows";
    return false;
#else
    return checkImage() && collectSources() && buildVolume() && writeImage() &&
           report();
#endif
  }

private:
  bool checkImage() {
    platform::FileInfo info;

    if (platform::getFileInfo(options.image, false, info)) {
      if (info.type == platform::FILE_DIRECTORY) {
        error = options.image + ": " + platform::getErrorMessage(EISDIR);
        return false;
      }

      if (!options.overwrite) {
        error = platform::getErrorMessage(EEXIST);
        return false;
      }

      collect.hasImage = true;
      collect.imageDevice = info.device;
      collect.imageFile = info.file;
    }

    return true;
  }

  bool collectSources() {
    if (!util::getSigningTime(time, error))
      return false;

    std::string epoch;

    if (platform::getEnvironment("SOURCE_DATE_EPOCH", epoch) &&
        !epoch.empty())
      collect.latestTime = time;

    if (options.puppetStrings)
      out << "PERCENT:-1.000000" << std::endl;

    collect.sources = options.sources;

    if (options.fileSystem != HFS_PLUS)
      collect.maxEmbeddedAttribute = image::apfs::MaxEmbeddedAttributeBytes;

    if (!source::collect(collect, collection, error))
      return false;

    image::VolumeInputEntry &root = collection.entries[0];
    root.modificationTime = time;

    if (options.hasVolumeName)
      root.name =
          options.volumeName.empty() ? "untitled" : options.volumeName;

    if (options.hasUid)
      root.uid = options.uid;

    if (options.hasGid)
      root.gid = options.gid;

    if (options.hasMode)
      root.mode = options.mode;

    if (collect.latestTime != INT64_MAX)
      ids.derive(collection.entries, time);

    return true;
  }

  bool buildVolume() {
    uint64_t sectors = 0; // of the volume; 0 for what its contents need

    if (options.sectors != 0) {
      sectors = image::getVolumeSectors(options.layout, options.sectors);

      if (sectors == 0) {
        error = platform::getErrorMessage(ENOSPC);
        return false;
      }
    }

    return options.fileSystem == HFS_PLUS ? buildHfsPlus(sectors)
                                          : buildApfs(sectors);
  }

  bool buildHfsPlus(uint64_t sectors) {
    image::HfsVolumeOptions volume;
    volume.time = time;
    volume.sectors = sectors;
    platform::LocalTime local;

    // An image with SOURCE_DATE_EPOCH does not depend on the time zone.
    if (collect.latestTime == INT64_MAX && platform::getLocalTime(time, local))
      volume.utcOffset = static_cast<int32_t>(
          util::toSeconds({local.year, local.month, local.day, local.hour,
                           local.minute, local.second}) -
          time);

    if (!ids.get("volume", volume.volumeId, sizeof(volume.volumeId), error) ||
        !hfsPlus.build(collection.entries, volume, error))
      return false;

    diskVolume = hfsPlus.getDiskVolume();
    return true;
  }

  bool buildApfs(uint64_t sectors) {
    image::ApfsVolumeOptions volume;
    volume.time = time;
    volume.sectors = sectors;
    volume.caseSensitive = options.fileSystem == APFS_CASE_SENSITIVE;

    if (!ids.get("container", volume.containerUuid,
                 sizeof(volume.containerUuid), error) ||
        !ids.get("volume", volume.volumeUuid, sizeof(volume.volumeUuid),
                 error) ||
        !apfs.build(collection.entries, volume, error))
      return false;

    diskVolume = apfs.getDiskVolume();
    return true;
  }

  bool writeImage() {
    image::GptIds gpt;

    if (!ids.get("disk", gpt.disk, sizeof(gpt.disk), error) ||
        !ids.get("partition", gpt.partition, sizeof(gpt.partition), error))
      return false;

    image::Disk disk;

    if (!image::layOutDisk(diskVolume, options.layout, options.sectors, gpt,
                           disk, error))
      return false;

    image::UdifWriterOptions udif;
    udif.compression = options.compression;
    udif.level = options.level;
    udif.threads = std::min(platform::getCpuCount(), MaxThreads);
    Progress progress(out);

    if (options.puppetStrings)
      udif.progress = [&progress](uint64_t done, uint64_t total) {
        progress.report(done, total);
      };

    ImageOutput output;

    if (!output.open(options.image, options.overwrite, error))
      return false;

    if (!image::writeUdif(disk, udif, output, error)) {
      if (output.isInterrupted())
        error = "interrupted";

      return false;
    }

    return source::checkEmptyFiles(collection, error) && output.commit(error);
  }

  bool report() {
    if (options.quiet)
      return true;

    // Not lexically: "link/../image" is not beside the link.
    const std::string path = platform::getRealPath(options.image);

    if (!options.plist) {
      out << "created: " << path << std::endl;
      return true;
    }

    plist::Value list = plist::makeArray();
    list.append(plist::makeString(path));
    out << plist::writeXML(list);
    return true;
  }

  const Options &options;
  std::ostream &out;
  std::string &error;
  int64_t time;
  source::CollectOptions collect;
  source::Collection collection;
  Ids ids;
  // The writer of options.fileSystem, and what it made.
  image::HfsPlusWriter hfsPlus;
  image::ApfsWriter apfs;
  image::DiskVolume diskVolume;
};

} // unnamed namespace

bool run(const Options &options, std::ostream &out, std::string &error) {
  return Creation(options, out, error).run();
}

} // namespace create
