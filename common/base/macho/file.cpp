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

#include "common/base/macho/file.h"

#include <algorithm>
#include <utility>

#include "common/base/macho/macho.h"

namespace macho {

namespace {

constexpr size_t FatHeaderSize = 8;
constexpr size_t FatArchSize = 20;
constexpr size_t FatArch64Size = 32;

// More architectures than this are a Java class file (whose version takes
// the place of the count) or garbage.
constexpr uint32_t MaxFatArchs = 30;
static_assert(MaxContainerHeaderSize ==
                  FatHeaderSize + MaxFatArchs * FatArch64Size,
              "the header of the most slices");

// The largest alignment that a universal file may ask for (2^15, as
// lipo writes it at most).
constexpr uint32_t MaxAlign = 15;

// The alignment of the slices that assemble() writes.
constexpr uint32_t SliceAlignmentLog2 = 14;
constexpr uint64_t SliceAlignment = uint64_t(1) << SliceAlignmentLog2;

} // unnamed namespace

bool isMachO(const util::Bytes &data) {
  if (data.size() < 8)
    return false;

  const uint32_t be = util::readBE32(data.data());
  bool is64, bigEndian;

  if (readThinMagic(data.data(), data.size(), is64, bigEndian))
    return true;

  return (be == MagicFat || be == MagicFat64) &&
         util::readBE32(data.data() + 4) <= MaxFatArchs &&
         util::readBE32(data.data() + 4) > 0;
}

bool parseContainer(const util::Bytes &data, Container &container,
                    std::string &error) {
  return parseContainerHeader(data.data(), data.size(), data.size(),
                              container, error);
}

bool parseContainerHeader(const uint8_t *data, size_t size, uint64_t fileSize,
                          Container &container, std::string &error) {
  Container result;

  if (size < 8) {
    error = "the file is too small for a Mach-O file";
    return false;
  }

  const uint32_t be = util::readBE32(data);
  bool is64, bigEndian;

  if (readThinMagic(data, size, is64, bigEndian)) {
    if (size < (is64 ? 32u : 28u)) {
      error = "the Mach-O header is truncated";
      return false;
    }

    Slice slice;
    slice.cpuType = read32(data + 4, bigEndian);
    slice.cpuSubtype = read32(data + 8, bigEndian);
    slice.size = fileSize;
    result.slices.push_back(slice);
    container = result;
    return true;
  }

  if (be != MagicFat && be != MagicFat64) {
    error = "not a Mach-O file";
    return false;
  }

  result.fat = true;
  result.fat64 = be == MagicFat64;
  const uint32_t count = util::readBE32(data + 4);
  const size_t entrySize = result.fat64 ? FatArch64Size : FatArchSize;

  if (count == 0 || count > MaxFatArchs) {
    error = "not a Mach-O file";
    return false;
  }

  const size_t headerEnd = FatHeaderSize + count * entrySize;

  if (headerEnd > size) {
    error = "the header of the universal file is truncated";
    return false;
  }

  result.headerSize = headerEnd;

  for (uint32_t i = 0; i < count; ++i) {
    const uint8_t *entry = data + FatHeaderSize + i * entrySize;
    Slice slice;
    slice.cpuType = util::readBE32(entry);
    slice.cpuSubtype = util::readBE32(entry + 4);

    if (result.fat64) {
      slice.offset = util::readBE64(entry + 8);
      slice.size = util::readBE64(entry + 16);
      slice.align = util::readBE32(entry + 24);
    } else {
      slice.offset = util::readBE32(entry + 8);
      slice.size = util::readBE32(entry + 12);
      slice.align = util::readBE32(entry + 16);
    }

    if (slice.offset < headerEnd || slice.offset > fileSize ||
        slice.size > fileSize - slice.offset || slice.size == 0) {
      error = "architecture " + getArchName(slice.cpuType, slice.cpuSubtype) +
              " is outside of the universal file";
      return false;
    }

    if (slice.align > MaxAlign) {
      error = "architecture " + getArchName(slice.cpuType, slice.cpuSubtype) +
              " has an invalid alignment";
      return false;
    }

    for (const Slice &other : result.slices) {
      if (slice.offset < other.offset + other.size &&
          other.offset < slice.offset + slice.size) {
        error = "the architectures of the universal file overlap";
        return false;
      }
    }

    result.slices.push_back(slice);
  }

  container = result;
  return true;
}

namespace {

// The index of the slice for a Mac with the CPU of this host.
size_t findNativeSlice(const Container &container) {
#if defined(__x86_64__) || defined(__i386__)
  static const uint32_t Preferred[][2] = {{CPUTypeX8664, CPUSubtypeX86All},
                                          {CPUTypeX8664, CPUSubtypeX8664H},
                                          {CPUTypeX86, CPUSubtypeX86All}};
#elif defined(__aarch64__) || defined(__arm__)
  static const uint32_t Preferred[][2] = {{CPUTypeARM64, CPUSubtypeARM64E},
                                          {CPUTypeARM64, CPUSubtypeARM64All}};
#else
  static const uint32_t Preferred[][2] = {{0, 0}};
#endif

  for (const auto &arch : Preferred) {
    for (size_t i = 0; i < container.slices.size(); ++i) {
      const Slice &slice = container.slices[i];

      if (slice.cpuType == arch[0] &&
          (slice.cpuSubtype & CPUSubtypeMask) == arch[1])
        return i;
    }
  }

  return 0;
}

} // unnamed namespace

std::vector<size_t> getSliceOrder(const Container &container,
                                  bool nativeFirst) {
  std::vector<size_t> order;

  for (size_t i = 0; i < container.slices.size(); ++i)
    order.push_back(i);

  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
    const Slice &x = container.slices[a];
    const Slice &y = container.slices[b];
    return std::make_pair(static_cast<int32_t>(x.cpuType),
                          static_cast<int32_t>(x.cpuSubtype)) <
           std::make_pair(static_cast<int32_t>(y.cpuType),
                          static_cast<int32_t>(y.cpuSubtype));
  });

  if (nativeFirst && !order.empty()) {
    const auto native = std::find(order.begin(), order.end(),
                                  findNativeSlice(container));
    std::rotate(order.begin(), native, native + 1);
  }

  return order;
}

util::Bytes assemble(const Container &container,
                     const std::vector<util::Bytes> &slices) {
  if (!container.fat)
    return slices.empty() ? util::Bytes() : slices.front();

  const size_t entrySize = container.fat64 ? FatArch64Size : FatArchSize;
  util::Bytes out;
  util::appendBE32(out, container.fat64 ? MagicFat64 : MagicFat);
  util::appendBE32(out, static_cast<uint32_t>(slices.size()));
  out.resize(FatHeaderSize + slices.size() * entrySize);

  for (size_t i = 0; i < slices.size(); ++i) {
    const Slice &slice = container.slices[i];
    const uint64_t offset = util::alignUp(out.size(), SliceAlignment);
    uint8_t *entry = out.data() + FatHeaderSize + i * entrySize;
    util::writeBE32(entry, slice.cpuType);
    util::writeBE32(entry + 4, slice.cpuSubtype);

    if (container.fat64) {
      util::writeBE64(entry + 8, offset);
      util::writeBE64(entry + 16, slices[i].size());
      util::writeBE32(entry + 24, SliceAlignmentLog2);
    } else {
      util::writeBE32(entry + 8, static_cast<uint32_t>(offset));
      util::writeBE32(entry + 12, static_cast<uint32_t>(slices[i].size()));
      util::writeBE32(entry + 16, SliceAlignmentLog2);
    }

    out.resize(offset, 0);
    util::append(out, slices[i]);
  }

  return out;
}

bool checkSliceSizes(const Container &container,
                     const std::vector<uint64_t> &sizes, std::string &error,
                     uint64_t limit) {
  if (!container.fat || container.fat64)
    return true;

  // The layout of assemble().
  uint64_t end = FatHeaderSize + sizes.size() * FatArchSize;

  for (uint64_t size : sizes) {
    const uint64_t offset = util::alignUp(end, SliceAlignment);

    // macOS also refuses to load a file with a slice that ends above 4 GiB.
    if (offset + size > limit) {
      error = "the universal file would be too large for its 32-bit header";
      return false;
    }

    end = offset + size;
  }

  return true;
}

util::Bytes assemble(const Container &container,
                     std::vector<util::Bytes> &&slices) {
  if (!container.fat)
    return slices.empty() ? util::Bytes() : std::move(slices.front());

  return assemble(container, slices);
}

} // namespace macho
