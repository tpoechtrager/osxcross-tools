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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#include "filter/arch.h"

#include <algorithm>

#include "common/base/macho/file.h"
#include "common/base/macho/macho.h"

namespace filter {

namespace {

bool isWanted(const macho::Slice &slice, const std::vector<Cpu> &wanted) {
  const uint32_t subtype = slice.cpuSubtype & macho::CPUSubtypeMask;

  for (const Cpu &cpu : wanted) {
    if (cpu.first == slice.cpuType && cpu.second == subtype)
      return true;
  }

  return false;
}

} // unnamed namespace

Thinning thin(const archive::Source &file, const std::vector<Cpu> &wanted,
              std::unique_ptr<archive::Source> &result, std::string &error) {
  const size_t size = static_cast<size_t>(
      std::min<uint64_t>(macho::MaxContainerHeaderSize, file.size()));
  util::Bytes head(size);

  if (size && !file.read(0, head.data(), size, error))
    return FAILED;

  macho::Container container;
  std::string reason;

  // Anything else, also a damaged file, is copied as it is.
  if (!macho::isMachO(head) ||
      !macho::parseContainerHeader(head.data(), size, file.size(), container,
                                   reason))
    return UNCHANGED;

  macho::Container kept = container;
  kept.slices.clear();

  for (const macho::Slice &slice : container.slices) {
    if (isWanted(slice, wanted))
      kept.slices.push_back(slice);
  }

  if (kept.slices.empty())
    return EXCLUDED;

  if (kept.slices.size() == container.slices.size())
    return UNCHANGED;

  if (kept.slices.size() == 1) {
    result.reset(new archive::SliceSource(file, kept.slices[0].offset,
                                          kept.slices[0].size));
    return THINNED;
  }

  std::vector<uint64_t> sizes;

  for (const macho::Slice &slice : kept.slices)
    sizes.push_back(slice.size);

  if (!macho::checkSliceSizes(kept, sizes, error))
    return FAILED;

  std::vector<util::Bytes> slices;

  for (const macho::Slice &slice : kept.slices) {
    util::Bytes bytes(static_cast<size_t>(slice.size));

    if (!bytes.empty() &&
        !file.read(slice.offset, bytes.data(), bytes.size(), error))
      return FAILED;

    slices.push_back(std::move(bytes));
  }

  result.reset(new archive::BufferSource(
      macho::assemble(kept, std::move(slices))));
  return THINNED;
}

} // namespace filter
