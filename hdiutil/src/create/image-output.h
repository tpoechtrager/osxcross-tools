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

#ifndef OSXCROSS_HDIUTIL_CREATE_IMAGE_OUTPUT_H
#define OSXCROSS_HDIUTIL_CREATE_IMAGE_OUTPUT_H

#include <memory>
#include <string>

#include "common/base/platform/platform.h"
#include "common/base/util/output-file.h"
#include "common/formats/compress/sink.h"

namespace create {

// The image, written to a temporary file next to it. SIGINT, SIGTERM, SIGHUP
// and SIGPIPE are held back while that file exists: the next write fails, and
// the signal ends the program once the file is gone.
class ImageOutput : public compress::Sink {
public:
  bool open(const std::string &path, bool overwrite, std::string &error);

  bool write(const uint8_t *data, size_t size) override;

  // Whether a signal made a write fail.
  bool isInterrupted() const { return block && block->isPending(); }

  // Renames the temporary file to the image.
  bool commit(std::string &error) { return file.commit(error); }

private:
  // Released after 'file' is destroyed, which removes the temporary file.
  std::unique_ptr<platform::SignalBlock> block;
  util::OutputFile file;
};

} // namespace create

#endif // OSXCROSS_HDIUTIL_CREATE_IMAGE_OUTPUT_H
