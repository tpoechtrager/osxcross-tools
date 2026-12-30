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

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/output-file.h"
#include "common/formats/compress/sink.h"

namespace diskimage {

// The image, written to a temporary file next to it. SIGINT, SIGTERM, SIGHUP
// and SIGPIPE are held back while that file exists: the next write fails, and
// the signal ends the program once the file is gone.
class ImageOutput : public compress::Sink {
public:
  // 'inputs' are the files that 'path' must not be (device and file number).
  bool open(const std::string &path, bool overwrite,
            const std::vector<std::pair<uint64_t, uint64_t> > &inputs,
            std::string &error);

  bool write(const uint8_t *data, size_t size) override;

  // Whether a signal made a write fail.
  bool isInterrupted() const { return block && block->isPending(); }

  // The file that is written; it exists until commit().
  const std::string &getTemporaryPath() const {
    return file.getTemporaryPath();
  }

  // Renames the temporary file to the image.
  bool commit(std::string &error) {
    return file.commit(error, block.get());
  }

private:
  // Released after 'file' is destroyed, which removes the temporary file.
  std::unique_ptr<platform::SignalBlock> block;
  util::OutputFile file;
};

} // namespace diskimage

#endif // OSXCROSS_COMMON_FORMATS_DISKIMAGE_IMAGE_OUTPUT_H
