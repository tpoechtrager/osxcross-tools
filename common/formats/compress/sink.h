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

#ifndef OSXCROSS_COMMON_FORMATS_COMPRESS_SINK_H
#define OSXCROSS_COMMON_FORMATS_COMPRESS_SINK_H

// Where the writers of the tool send their output. The tar writer and the xz
// encoder are chained through it, and the tests collect the bytes in a
// MemorySink. A file-backed sink is part of the tool, not of this layer.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace compress {

class Sink {
public:
  virtual ~Sink() {}

  // Takes all of the bytes or fails; a failed sink stays failed.
  virtual bool write(const uint8_t *data, size_t size) = 0;
};

// Where the stream decoders get the compressed bytes from.
class StreamInput {
public:
  virtual ~StreamInput() {}

  // Stores the next bytes of the stream in 'buffer' (at most 'capacity') and
  // their number in 'count', which is 0 only at the end of the input. Fails
  // with a reason if the input cannot be read.
  virtual bool read(uint8_t *buffer, size_t capacity, size_t &count,
                    std::string &error) = 0;
};

// Collects everything that is written to it.
class MemorySink : public Sink {
public:
  bool write(const uint8_t *data, size_t size) override {
    bytes.insert(bytes.end(), data, data + size);
    return true;
  }

  std::vector<uint8_t> bytes;
};

} // namespace compress

#endif // OSXCROSS_COMMON_FORMATS_COMPRESS_SINK_H
