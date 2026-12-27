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

#include "create/image-output.h"

#include <utility>
#include <vector>

namespace create {

bool ImageOutput::open(const std::string &path, bool overwrite,
                       std::string &error) {
  block.reset(new platform::SignalBlock);
  // The sources were checked against the path when they were collected.
  return file.open(path, overwrite,
                   std::vector<std::pair<uint64_t, uint64_t> >(), error);
}

bool ImageOutput::write(const uint8_t *data, size_t size) {
  return !block->isPending() && file.write(data, size);
}

} // namespace create
