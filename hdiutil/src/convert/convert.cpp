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

#include "convert/convert.h"

#include <algorithm>
#include <cerrno>
#include <functional>
#include <utility>

#include "common/base/platform/attributes.h"
#include "common/base/platform/platform.h"
#include "common/base/udif/trailer.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/diskimage/image-output.h"
#include "common/formats/image/disk-copy.h"
#include "common/formats/image/raw-writer.h"
#include "common/formats/image/udif-checksum.h"
#include "common/formats/image/udif-writer.h"
#include "output/report.h"

namespace convert {

namespace {

const unsigned MaxThreads = 16;

unsigned getThreads() {
  return std::min(platform::getCpuCount(), MaxThreads);
}

// Checks the checksums of the image in 'file'.
bool checkImage(const archive::Source &file, const std::string &name,
                std::vector<std::string> *warnings, std::string &error) {
  image::UdifImage reader;

  if (!reader.open(file, error))
    return false;

  std::string reason;
  const image::ChecksumResult result =
      image::verifyUdif(file, reader, getThreads(), reason);

  if (result == image::CHECKSUM_VALID)
    return true;

  if (result == image::CHECKSUM_MISSING && warnings) {
    warnings->push_back(name + ": " + reason);
    return true;
  }

  error = result == image::CHECKSUM_INVALID ? "checksum is INVALID" : reason;

  if (result == image::CHECKSUM_INVALID && !reason.empty())
    error += " (" + reason + ")";

  error = name + ": " + error;
  return false;
}

class Conversion {
public:
  Conversion(const Options &options, std::ostream &out,
             std::vector<std::string> &warnings, std::string &error)
      : options(options), out(out), warnings(warnings), error(error),
        progress(out) {}

  bool run() {
#ifdef _WIN32
    error = "converting disk images is not supported on Windows";
    return false;
#else
    if (!checkTarget() || !openSource())
      return false;

    if (!write())
      return false;

    if (!options.quiet)
      output::printCreated(out, options.image, options.plist);

    return true;
#endif
  }

private:
  // Before the source is read, as that can take long.
  bool checkTarget() {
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
    }

    return true;
  }

  bool openSource() {
    if (!platform::getFileInfo(options.source, true, sourceInfo)) {
      error = options.source + ": " + platform::getErrorMessage(errno);
      return false;
    }

    if (sourceInfo.type != platform::FILE_REGULAR) {
      error = options.source + ": not a file; folders, sparse bundles and "
                               "devices are not supported";
      return false;
    }

    if (!file.open(options.source, error))
      return false;

    if (options.puppetStrings)
      progress.report(0, 0);

    image::DiskFile type;

    if (!image::classifyDiskFile(file, type, error))
      return false;

    switch (type) {
    case image::DISK_UDIF:
      return openImage();
    case image::DISK_ENCRYPTED:
      error = options.source + ": encrypted images are not supported";
      return false;
    case image::DISK_SEGMENT:
      error = options.source + ": segmented images are not supported";
      return false;
    case image::DISK_SPARSE:
      error = options.source + ": sparse images are not supported";
      return false;
    case image::DISK_OTHER:
      break;
    }

    return openRaw();
  }

  bool openImage() {
    if (options.rawSource) {
      error = options.source + ": a UDIF image is not a raw disk";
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
        !checkImage(file, options.source, &warnings, error))
      return false;

    uint8_t trailer[udif::TrailerSize];

    if (!file.read(file.size() - sizeof(trailer), trailer, sizeof(trailer),
                   error))
      return false;

    // A signature covers the bytes of the image, which change.
    if (udif::getSignatureOffset(trailer) != 0 ||
        udif::getSignatureLength(trailer) != 0)
      warnSignature();

    if (!udif.otherResources().empty()) {
      std::string names;

      for (const std::string &name : udif.otherResources())
        names += (names.empty() ? "" : ", ") + name;

      warnings.push_back(options.source +
                         ": the resources of the image are not kept (" +
                         names + "), such as a licence to accept");
    }

    return true;
  }

  bool openRaw() {
    bool damaged = false;

    if (!image::getRawDisk(file, options.rawSource, disk, error, &damaged)) {
      error = "image not recognized (" + error + ")";

      if (!options.rawSource && !damaged)
        error += "; -srcimagekey diskimage-class=CRawDiskImage takes it as a "
                 "raw disk";

      return false;
    }

    // codesign keeps the signature of such a file in attributes.
    std::vector<std::string> attributes;

    if (platform::listAttributes(options.source, attributes)) {
      for (const std::string &name : attributes) {
        if (name.find("com.apple.cs.") != std::string::npos) {
          warnSignature();
          break;
        }
      }
    }

    return true;
  }

  void warnSignature() {
    warnings.push_back(options.source +
                       ": the signature is not kept; sign the new image");
  }

  bool write() {
    diskimage::ImageOutput target;

    if (!target.open(options.image, options.overwrite,
                     {{sourceInfo.device, sourceInfo.file}}, error))
      return false;

    std::function<void(uint64_t, uint64_t)> report;

    if (options.puppetStrings)
      report = [this](uint64_t done, uint64_t total) {
        progress.report(done, total);
      };

    bool written;

    if (options.raw) {
      written = image::writeRawDisk(disk, report, target, error);
    } else {
      image::UdifWriterOptions writer;
      writer.compression = options.compression;
      writer.level = options.level;
      writer.threads = options.tasks != 0
                           ? std::min(options.tasks, MaxThreads)
                           : getThreads();
      writer.progress = report;
      written = image::writeUdif(disk, writer, target, error);
    }

    if (!written) {
      if (target.isInterrupted())
        error = "interrupted";

      return false;
    }

    return checkSource() && checkResult(target) && target.commit(error);
  }

  // The source was read more than once, so it must not have changed.
  bool checkSource() {
    platform::FileInfo info;

    if (platform::getFileInfo(options.source, true, info) &&
        info.size == sourceInfo.size &&
        info.modificationTime == sourceInfo.modificationTime &&
        info.device == sourceInfo.device && info.file == sourceInfo.file)
      return true;

    error = options.source + ": changed while it was read";
    return false;
  }

  // Reads the new image back before it gets its name.
  bool checkResult(const diskimage::ImageOutput &target) {
    archive::FileSource result;

    if (!result.open(target.getTemporaryPath(), error))
      return false;

    if (!options.raw)
      return checkImage(result, options.image, nullptr, error);

    if (image::checkRawDisk(disk, result, error))
      return true;

    error = options.image + ": " + error;
    return false;
  }

  const Options &options;
  std::ostream &out;
  std::vector<std::string> &warnings;
  std::string &error;
  output::Progress progress;
  platform::FileInfo sourceInfo;
  // 'disk' reads from these.
  archive::FileSource file;
  image::UdifImage udif;
  image::Disk disk;
};

} // unnamed namespace

bool run(const Options &options, std::ostream &out,
         std::vector<std::string> &warnings, std::string &error) {
  return Conversion(options, out, warnings, error).run();
}

} // namespace convert
