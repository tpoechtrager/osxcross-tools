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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_SOURCE_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_SOURCE_H

// Where the readers of the archive formats get their bytes from: a range of
// bytes that can be read at any offset. The readers never load all of it.
// The tool reads files with it, the tests memory.

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace archive {

class Source {
public:
  virtual ~Source() {}

  virtual uint64_t size() const = 0;

  // Reads exactly 'size' bytes starting at 'offset'. Fails, with a reason in
  // 'error', if the range is not inside the source or if reading fails. It
  // may be called by several threads at once.
  virtual bool read(uint64_t offset, uint8_t *buffer, size_t size,
                    std::string &error) const = 0;
};

// A buffer in memory; it must stay valid as long as the source is used.
class MemorySource : public Source {
public:
  MemorySource(const uint8_t *data, size_t size) : data(data), length(size) {}

  explicit MemorySource(const std::vector<uint8_t> &bytes)
      : data(bytes.data()), length(bytes.size()) {}

  uint64_t size() const override { return length; }
  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override;

private:
  const uint8_t *data;
  size_t length;
};

// Bytes that the source keeps, with the checks of MemorySource.
class BufferSource : public Source {
public:
  explicit BufferSource(std::vector<uint8_t> bytes)
      : bytes(std::move(bytes)) {}

  uint64_t size() const override { return bytes.size(); }
  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override {
    return MemorySource(bytes).read(offset, buffer, size, error);
  }

private:
  std::vector<uint8_t> bytes;
};

// A part of another source, which must outlive it. The window must be inside
// the base; if it is not, every read fails.
class SliceSource : public Source {
public:
  SliceSource(const Source &base, uint64_t offset, uint64_t size);

  uint64_t size() const override { return length; }
  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override;

private:
  const Source &base;
  uint64_t start;
  uint64_t length;
  bool valid;
};

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_SOURCE_H
