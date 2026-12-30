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

#ifndef OSXCROSS_COMMON_FORMATS_DISKIMAGE_ATTRIBUTE_SOURCE_H
#define OSXCROSS_COMMON_FORMATS_DISKIMAGE_ATTRIBUTE_SOURCE_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/formats/archive/source.h"

namespace diskimage {

// The last value of a large attribute that was read. An extended attribute
// can only be read as a whole, so one value is kept for all of them while it
// is read in pieces.
struct AttributeCache {
  AttributeCache() : owner(nullptr) {}

  platform::Mutex mutex;
  const void *owner;
  std::vector<uint8_t> value;
};

// The value of an attribute of a file, folder or link, which is read again
// when it is needed. A read fails if it is not the value that was collected.
class AttributeSource : public archive::Source {
public:
  AttributeSource(const std::shared_ptr<AttributeCache> &cache,
                  const std::string &path, const std::string &name,
                  const std::vector<uint8_t> &value);

  uint64_t size() const override { return length; }

  bool read(uint64_t offset, uint8_t *buffer, size_t count,
            std::string &error) const override;

private:
  std::shared_ptr<AttributeCache> cache;
  std::string path;
  std::string name;
  uint64_t length;
  std::vector<uint8_t> digest; // of the value that was collected
};

} // namespace diskimage

#endif // OSXCROSS_COMMON_FORMATS_DISKIMAGE_ATTRIBUTE_SOURCE_H
