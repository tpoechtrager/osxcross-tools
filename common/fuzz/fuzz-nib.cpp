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

// libFuzzer target for resources/nib-archive. Errors in the input are fine;
// an archive that is read must be written again with the same bytes.

#include <cstddef>
#include <cstdint>
#include <string>

#include "common/formats/resources/nib-archive.h"

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  const util::Bytes input(data, data + size);
  resources::NibArchive archive;
  util::Bytes output;
  std::string error;

  if (resources::parseNibArchive(input, archive, error) &&
      (!resources::writeNibArchive(archive, output, error) || output != input))
    __builtin_trap();

  return 0;
}
