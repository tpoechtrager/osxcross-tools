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
 *  exception for OpenSSL; see common/COPYING.                        *
 ***********************************************************************/

#include "common/formats/diskimage/convert.h"

#include <cerrno>

#include "common/base/platform/attributes.h"
#include "common/base/platform/platform.h"
#include "common/base/udif/trailer.h"
#include "common/base/util/file.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/image/disk-copy.h"
#include "common/formats/image/raw-writer.h"
#include "common/formats/image/udif-checksum.h"

namespace diskimage {

namespace {

// Checks the checksums of the image in 'file'.
// A missing checksum is an error unless 'note' takes why.
bool checkImage(const archive::Source &file, const image::UdifImage &reader,
                const std::string &name, std::string *note,
                std::string &error) {
  std::string reason;
  const image::ChecksumResult result =
      image::verifyUdif(file, reader, getThreadCount(0), reason);

  if (result == image::CHECKSUM_VALID)
    return true;

  if (result == image::CHECKSUM_MISSING && note) {
    *note = reason;
    return true;
  }

  error = result == image::CHECKSUM_INVALID ? "checksum is INVALID" : reason;

  if (result == image::CHECKSUM_INVALID && !reason.empty())
    error += " (" + reason + ")";

  error = name + ": " + error;
  return false;
}

std::string resolveFolders(const std::string &path) {
  return platform::getRealPath(util::getDirName(path)) + "/" +
         util::getBaseName(path);
}

class Conversion {
public:
  Conversion(const ConvertRequest &request, ConvertNotes &notes,
             std::string &error)
      : request(request), notes(notes), error(error), unrecognized(false),
        inPlace(false) {}

  ConvertResult run() {
    if (checkTarget() && openSource() && write())
      return CONVERTED;

    return unrecognized ? UNRECOGNIZED_RAW : CONVERT_FAILED;
  }

private:
  // Before the source is read, as that can take long.
  bool checkTarget() {
    platform::FileInfo info;

    if (!checkDestination(request.image, request.overwrite, destination.exists,
                          info, error))
      return false;

    if (destination.exists)
      destination.file = std::make_pair(info.device, info.file);

    return true;
  }

  bool openSource() {
    if (!platform::getFileInfo(request.source, true, sourceInfo)) {
      error = request.source + ": " + platform::getErrorMessage(errno);
      return false;
    }

    if (sourceInfo.type != platform::FILE_REGULAR) {
      error = request.source + ": not a file; folders, sparse bundles and "
                               "devices are not supported";
      return false;
    }

    inPlace = request.replaceSource && sourceInfo.linkCount == 1 &&
              resolveFolders(request.source) == resolveFolders(request.image);

    if (!file.open(request.source, error))
      return false;

    if (request.progress)
      request.progress(0, 0);

    image::DiskFile type;

    if (!image::classifyDiskFile(file, type, error))
      return false;

    switch (type) {
    case image::DISK_UDIF:
      return openImage();
    case image::DISK_ENCRYPTED:
      error = request.source + ": encrypted images are not supported";
      return false;
    case image::DISK_SEGMENT:
      error = request.source + ": segmented images are not supported";
      return false;
    case image::DISK_SPARSE:
      error = request.source + ": sparse images are not supported";
      return false;
    case image::DISK_OTHER:
      break;
    }

    return openRaw();
  }

  bool openImage() {
    if (request.mode == FORCED_RAW) {
      error = request.source + ": a UDIF image is not a raw disk";
      return false;
    }

    bool unsupported = false;

    if (!udif.open(file, error, &unsupported)) {
      if (!unsupported)
        error = "image not recognized (" + error + ")";

      return false;
    }

    // The tables first: a check of all blocks can take long, as blocks may
    // share their stored data.
    if (!image::getUdifDisk(file, udif, disk, error) ||
        // The source is lost in place, so it must be known to be intact.
        !checkImage(file, udif, request.source,
                    inPlace ? nullptr : &notes.checksum, error))
      return false;

    uint8_t trailer[udif::TrailerSize];

    if (!file.read(file.size() - sizeof(trailer), trailer, sizeof(trailer),
                   error))
      return false;

    // A signature covers the bytes of the image, which change.
    if (udif::getSignatureOffset(trailer) != 0 ||
        udif::getSignatureLength(trailer) != 0)
      notes.signature = true;

    notes.resources = udif.otherResources();
    return true;
  }

  bool openRaw() {
    bool damaged = false;
    const bool forced = request.mode == FORCED_RAW;

    if (!image::getRawDisk(file, forced, disk, error, &damaged)) {
      error = "image not recognized (" + error + ")";
      unrecognized = !forced && !damaged;
      return false;
    }

    // codesign keeps the signature of such a file in attributes.
    std::vector<std::string> attributes;

    if (platform::listAttributes(request.source, attributes)) {
      for (const std::string &name : attributes) {
        if (name.find("com.apple.cs.") != std::string::npos) {
          notes.signature = true;
          break;
        }
      }
    }

    return true;
  }

  bool write() {
    ImageOutput target;

    const std::pair<uint64_t, uint64_t> source(sourceInfo.device,
                                               sourceInfo.file);
    std::vector<std::pair<uint64_t, uint64_t> > inputs;
    if (!inPlace)
      inputs.push_back(source);

    return (inPlace ? target.open(request.image, true, inputs, error, &source,
                                  /*keepMode=*/true)
                    : target.open(request.image, destination, inputs, error)) &&
           writeDisk(disk, request.format, request.progress, target, error) &&
           checkSource() && checkResult(target) &&
           // Reading the result back and writing it to the disk take long.
           (!inPlace || (target.sync(error) && lastCheck())) &&
           target.commit(error);
  }

  // The source was read more than once, so it must not have changed.
  bool checkSource() {
    platform::FileInfo info;

    if (platform::getFileInfo(request.source, true, info) &&
        info.size == sourceInfo.size &&
        info.modificationTime == sourceInfo.modificationTime &&
        info.device == sourceInfo.device && info.file == sourceInfo.file &&
        // In place, another name would keep the old contents.
        (!inPlace || info.linkCount == 1))
      return true;

    error = request.source + ": changed while it was read";
    return false;
  }

  bool lastCheck() {
    if (request.beforeLastCheck)
      request.beforeLastCheck();

    return checkSource();
  }

  // Reads the new image back before it gets its name.
  bool checkResult(const ImageOutput &target) {
    archive::FileSource result;

    if (!result.open(target.getTemporaryPath(), error))
      return false;

    if (!request.format.raw) {
      image::UdifImage reader;
      return reader.open(result, error) &&
             checkImage(result, reader, request.image, nullptr, error);
    }

    if (image::checkRawDisk(disk, result, error))
      return true;

    error = request.image + ": " + error;
    return false;
  }

  const ConvertRequest &request;
  ConvertNotes &notes;
  std::string &error;
  bool unrecognized;
  bool inPlace; // the image replaces the source
  platform::FileInfo sourceInfo;
  Destination destination;
  // 'disk' reads from these.
  archive::FileSource file;
  image::UdifImage udif;
  image::Disk disk;
};

} // unnamed namespace

ConvertResult convert(const ConvertRequest &request, ConvertNotes &notes,
                      std::string &error) {
  return Conversion(request, notes, error).run();
}

} // namespace diskimage
