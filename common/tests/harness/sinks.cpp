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

#include "common/tests/harness/sinks.h"

#include <unistd.h>

#include <algorithm>

namespace harness {

FileSink::FileSink(const std::string &path, bool sparse)
    : file(std::fopen(path.c_str(), "wb")), sparse(sparse), position(0) {}

FileSink::~FileSink() { close(); }

bool FileSink::write(const uint8_t *data, size_t size) {
  if (file == nullptr)
    return false;

  const size_t block = 4096;

  while (size != 0) {
    size_t step = std::min(size, block);
    bool zeros = sparse;

    for (size_t i = 0; zeros && i < step; i++)
      zeros = data[i] == 0;

    if (zeros) {
      if (fseeko(file, static_cast<off_t>(step), SEEK_CUR) != 0)
        return false;
    } else if (std::fwrite(data, 1, step, file) != step) {
      return false;
    }

    position += step;
    data += step;
    size -= step;
  }

  return true;
}

bool FileSink::close() {
  if (file == nullptr)
    return true;

  bool ok = std::fflush(file) == 0 &&
            ftruncate(fileno(file), static_cast<off_t>(position)) == 0;
  ok = std::fclose(file) == 0 && ok;
  file = nullptr;
  return ok;
}

} // namespace harness
