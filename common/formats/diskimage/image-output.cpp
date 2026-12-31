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

#include "common/formats/diskimage/image-output.h"

#include <algorithm>
#include <cerrno>

#include "common/formats/image/raw-writer.h"
#include "common/formats/image/udif-writer.h"

namespace diskimage {

namespace {

const unsigned MaxThreads = 16;

} // unnamed namespace

unsigned getThreadCount(unsigned threads) {
  return std::min(threads != 0 ? threads : platform::getCpuCount(),
                  MaxThreads);
}

bool checkDestination(const std::string &path, bool overwrite, bool &exists,
                      platform::FileInfo &info, std::string &error) {
  exists = platform::getFileInfo(path, false, info);

  if (!exists)
    return true;

  if (info.type == platform::FILE_DIRECTORY) {
    error = path + ": " + platform::getErrorMessage(EISDIR);
    return false;
  }

  if (overwrite)
    return true;

  error = platform::getErrorMessage(EEXIST);
  return false;
}

bool ImageOutput::open(
    const std::string &path, bool overwrite,
    const std::vector<std::pair<uint64_t, uint64_t> > &inputs,
    std::string &error, const std::pair<uint64_t, uint64_t> *replaced,
    bool keepMode) {
  block.reset(new platform::SignalBlock);
  return file.open(path, overwrite, inputs, error, replaced, keepMode);
}

bool ImageOutput::write(const uint8_t *data, size_t size) {
  return !block->isPending() && file.write(data, size);
}

bool writeDisk(const image::Disk &disk, const OutputFormat &format,
               const Progress &progress, ImageOutput &target,
               std::string &error) {
  bool written;

  if (format.raw) {
    written = image::writeRawDisk(disk, progress, target, error);
  } else {
    image::UdifWriterOptions udif;
    udif.compression = format.compression;
    udif.level = format.level;
    udif.threads = getThreadCount(format.threads);
    udif.progress = progress;
    written = image::writeUdif(disk, udif, target, error);
  }

  if (!written && target.isInterrupted())
    error = "interrupted";

  return written;
}

} // namespace diskimage
