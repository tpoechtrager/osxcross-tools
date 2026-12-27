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


// The input is a Bom file, listed as lsbom does with every field.

#include <cstddef>
#include <cstdint>
#include <string>

#include "common/formats/archive/bom-reader.h"
#include "common/formats/archive/source.h"

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  const archive::MemorySource source(data, size);
  archive::BomReader reader(source);
  std::string error;

  if (reader.open(error))
    reader.walk([](const std::string &, const archive::BomRecord &) {}, error);

  return 0;
}
