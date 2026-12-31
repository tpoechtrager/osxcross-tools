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

#ifndef OSXCROSS_COMMON_FORMATS_DISKIMAGE_IMAGE_OUTPUT_H
#define OSXCROSS_COMMON_FORMATS_DISKIMAGE_IMAGE_OUTPUT_H

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/output-file.h"
#include "common/formats/compress/sink.h"
#include "common/formats/image/disk-volume.h"
#include "common/formats/image/udif.h"

namespace diskimage {

// How the disk is written.
struct OutputFormat {
  OutputFormat()
      : raw(false), compression(image::UDIF_ZLIB), level(1), threads(0) {}

  bool raw;             // the disk without a container
  uint32_t compression; // of image::UdifWriterOptions
  int level;
  unsigned threads; // that compress; 0 for one per processor
};

// 'threads', or for 0 one per processor, at most 16.
unsigned getThreadCount(unsigned threads);

// Called while an image is written, and with (0, 0) before work whose length
// is not known yet. May be empty.
typedef std::function<void(uint64_t done, uint64_t total)> Progress;

// What is at the path of an image before it is made: nothing, or with
// 'overwrite' the file that the image may replace.
struct Destination {
  Destination() : exists(false), file(0, 0) {}

  bool exists;
  std::pair<uint64_t, uint64_t> file; // device and file number
};

// Whether an image may be made at 'path': a folder never, anything else there
// only with 'overwrite'. 'exists' and 'info' describe it, without following a
// link.
bool checkDestination(const std::string &path, bool overwrite, bool &exists,
                      platform::FileInfo &info, std::string &error);

// The image, written to a temporary file next to it. SIGINT, SIGTERM, SIGHUP
// and SIGPIPE are held back while that file exists: the next write fails, and
// the signal ends the program once the file is gone.
class ImageOutput : public compress::Sink {
public:
  // 'inputs' are the files that 'path' must not be (device and file number),
  // 'replaced' the one that it has to be and 'keepMode' whether the image
  // gets its mode, see util::OutputFile::open().
  bool open(const std::string &path, bool overwrite,
            const std::vector<std::pair<uint64_t, uint64_t> > &inputs,
            std::string &error,
            const std::pair<uint64_t, uint64_t> *replaced = nullptr,
            bool keepMode = false);

  // Only what was found at 'path' is replaced: the file of 'destination', or
  // nothing.
  bool open(const std::string &path, const Destination &destination,
            const std::vector<std::pair<uint64_t, uint64_t> > &inputs,
            std::string &error) {
    return open(path, destination.exists, inputs, error,
                destination.exists ? &destination.file : nullptr);
  }

  bool write(const uint8_t *data, size_t size) override;

  // Whether a signal made a write fail.
  bool isInterrupted() const { return block && block->isPending(); }

  // The file that is written; it exists until commit().
  const std::string &getTemporaryPath() const {
    return file.getTemporaryPath();
  }

  // See util::OutputFile::sync().
  bool sync(std::string &error) { return file.sync(error); }

  // Renames the temporary file to the image.
  bool commit(std::string &error) {
    return file.commit(error, block.get());
  }

private:
  // Released after 'file' is destroyed, which removes the temporary file.
  std::unique_ptr<platform::SignalBlock> block;
  util::OutputFile file;
};

// Writes 'disk' into 'target'.
bool writeDisk(const image::Disk &disk, const OutputFormat &format,
               const Progress &progress, ImageOutput &target,
               std::string &error);

} // namespace diskimage

#endif // OSXCROSS_COMMON_FORMATS_DISKIMAGE_IMAGE_OUTPUT_H
