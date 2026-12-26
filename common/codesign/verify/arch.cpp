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

#include "common/codesign/verify/arch.h"

#include <cerrno>
#include <cstdlib>

#include "common/base/macho/macho.h"

namespace verify {

namespace {

// Reads a number at 'p' and moves 'p' past it.
bool readNumber(const char *&p, uint32_t &value) {
  if (*p < '0' || *p > '9')
    return false;

  const int base = p[0] == '0' && (p[1] == 'x' || p[1] == 'X') ? 16 : 10;
  char *end = nullptr;
  errno = 0;
  const unsigned long long number = strtoull(p, &end, base);

  if (errno || number > 0xffffffffu)
    return false;

  value = static_cast<uint32_t>(number);
  p = end;
  return true;
}

bool parseNumbers(const std::string &text, uint32_t &type, bool &hasSubtype,
                  uint32_t &subtype) {
  const char *p = text.c_str();
  hasSubtype = false;

  if (!readNumber(p, type))
    return false;

  if (*p == ',') {
    ++p;

    if (*p) {
      if (!readNumber(p, subtype))
        return false;

      hasSubtype = true;
    }
  }

  return !*p;
}

} // unnamed namespace

bool isNumericArchitecture(const std::string &architecture) {
  uint32_t type, subtype;
  bool hasSubtype;
  return parseNumbers(architecture, type, hasSubtype, subtype);
}

bool isSingleArchitecture(const std::string &architecture) {
  uint32_t type, subtype;
  bool hasSubtype;

  if (architecture.empty())
    return false;

  return !parseNumbers(architecture, type, hasSubtype, subtype) || type;
}

std::vector<size_t> selectSlices(const macho::Container &container,
                                 const std::string &architecture) {
  const std::vector<size_t> order =
      macho::getSliceOrder(container, /*nativeFirst=*/true);

  if (!isSingleArchitecture(architecture))
    return order;

  std::vector<size_t> selected;
  uint32_t type, subtype = 0;
  bool hasSubtype;

  if (!parseNumbers(architecture, type, hasSubtype, subtype)) {
    for (size_t i : order) {
      const macho::Slice &slice = container.slices[i];

      if (macho::getArchName(slice.cpuType, slice.cpuSubtype) == architecture)
        selected.push_back(i);
    }

    return selected;
  }

  const uint32_t allSubtype =
      type == macho::CPUTypeX86 || type == macho::CPUTypeX8664
          ? macho::CPUSubtypeX86All
          : 0;
  int best = 0;

  for (size_t i = 0; i < container.slices.size(); ++i) {
    const macho::Slice &slice = container.slices[i];

    if (slice.cpuType != type)
      continue;

    const uint32_t found = slice.cpuSubtype & macho::CPUSubtypeMask;
    const int rank = hasSubtype && found == subtype ? 3
                     : found == allSubtype          ? 2
                                                    : 1;

    if (rank > best) {
      best = rank;
      selected.assign(1, i);
    }
  }

  return selected;
}

} // namespace verify
