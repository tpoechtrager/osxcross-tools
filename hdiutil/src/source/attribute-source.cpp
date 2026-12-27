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

#include "source/attribute-source.h"

#include <cerrno>
#include <cstring>

#include "common/base/platform/attributes.h"

namespace source {

bool AttributeSource::read(uint64_t offset, uint8_t *buffer, size_t count,
                           std::string &error) const {
  const platform::MutexLock lock(cache->mutex);

  if (cache->owner != this) {
    cache->owner = nullptr;

    if (!platform::readEntryAttribute(path, name, cache->value)) {
      error = path + ": " + name + ": " + platform::getErrorMessage(errno);
      return false;
    }

    cache->owner = this;
  }

  if (cache->value.size() != length || offset > length ||
      count > length - offset) {
    error = path + ": " + name + " changed while the image was made";
    return false;
  }

  memcpy(buffer, cache->value.data() + offset, count);
  return true;
}

} // namespace source
