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
 *  exception for OpenSSL; see productsign/COPYING.                    *
 ***********************************************************************/

#ifndef OSXCROSS_PRODUCTSIGN_PROGRAM_PACKAGE_OUTPUT_H
#define OSXCROSS_PRODUCTSIGN_PROGRAM_PACKAGE_OUTPUT_H

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/output-file.h"
#include "common/formats/compress/sink.h"

namespace program {

// The signed package, written through a util::OutputFile that is opened with
// the first data. From then on SIGINT, SIGTERM and SIGHUP are held back: the
// next write fails, and the signal ends the program once the temporary file is
// gone. Before the first data, while the time-stamp is requested, they end it
// at once.
class PackageOutput : public compress::Sink {
public:
  PackageOutput(const std::string &path,
                const std::vector<std::pair<uint64_t, uint64_t> > &inputs)
      : path(path), inputs(inputs), failed(false) {}

  bool write(const uint8_t *data, size_t size) override;

  // Renames the temporary file to the destination.
  bool commit(std::string &error);

  // Why the file could not be opened; empty otherwise.
  const std::string &getError() const { return error; }

private:
  std::string path;
  std::vector<std::pair<uint64_t, uint64_t> > inputs;
  // Released after 'file' is destroyed, which removes the temporary file.
  std::unique_ptr<platform::SignalBlock> block;
  util::OutputFile file;
  std::string error;
  bool failed;
};

} // namespace program

#endif // OSXCROSS_PRODUCTSIGN_PROGRAM_PACKAGE_OUTPUT_H
