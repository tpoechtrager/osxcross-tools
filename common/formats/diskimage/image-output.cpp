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

#include "common/formats/diskimage/image-output.h"

namespace diskimage {

bool ImageOutput::open(
    const std::string &path, bool overwrite,
    const std::vector<std::pair<uint64_t, uint64_t> > &inputs,
    std::string &error) {
  block.reset(new platform::SignalBlock);
  return file.open(path, overwrite, inputs, error);
}

bool ImageOutput::write(const uint8_t *data, size_t size) {
  return !block->isPending() && file.write(data, size);
}

} // namespace diskimage
