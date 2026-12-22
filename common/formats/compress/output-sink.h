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

#ifndef OSXCROSS_COMMON_FORMATS_COMPRESS_OUTPUT_SINK_H
#define OSXCROSS_COMMON_FORMATS_COMPRESS_OUTPUT_SINK_H

// A Sink that writes to a util::OutputFile, so that archive writers
// can produce a file that appears at its destination only when complete.

#include "common/base/util/output-file.h"
#include "common/formats/compress/sink.h"

namespace compress {

class OutputFileSink : public Sink {
public:
  explicit OutputFileSink(util::OutputFile &file) : file(file) {}

  bool write(const uint8_t *data, size_t size) override {
    return file.write(data, size);
  }

private:
  util::OutputFile &file;
};

} // namespace compress

#endif // OSXCROSS_COMMON_FORMATS_COMPRESS_OUTPUT_SINK_H
