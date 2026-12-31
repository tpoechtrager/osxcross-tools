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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_APPKIT_FLAGS_H
#define OSXCROSS_IBTOOL_APPKIT_FLAGS_H

// A word of flags, such as NSCellFlags.

#include <cstdint>

namespace appkit {

class Flags {
public:
  explicit Flags(uint32_t start = 0) : word(start) {}
  void set(uint32_t mask, bool on = true) {
    if (on)
      word |= mask;
  }
  bool empty() const { return !word; }
  // As the archive has it: a signed number.
  int64_t value() const { return static_cast<int32_t>(word); }

private:
  uint32_t word;
};

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_FLAGS_H
