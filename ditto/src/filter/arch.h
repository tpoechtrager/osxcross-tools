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

#ifndef OSXCROSS_DITTO_FILTER_ARCH_H
#define OSXCROSS_DITTO_FILTER_ARCH_H

// --arch: universal files are copied with the wanted architectures only, and
// thin Mach-O files of another one are left out.

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/formats/archive/source.h"

namespace filter {

// A CPU type and subtype.
typedef std::pair<uint32_t, uint32_t> Cpu;

enum Thinning {
  UNCHANGED, // not Mach-O, or all of its architectures are wanted
  THINNED,   // 'result' has the content to write
  EXCLUDED,  // Mach-O without a wanted architecture
  FAILED
};

// 'file' must outlive 'result'.
Thinning thin(const archive::Source &file, const std::vector<Cpu> &wanted,
              std::unique_ptr<archive::Source> &result, std::string &error);

} // namespace filter

#endif // OSXCROSS_DITTO_FILTER_ARCH_H
