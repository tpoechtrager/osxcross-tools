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

#ifndef OSXCROSS_IBTOOL_OUTPUT_BUDGET_H
#define OSXCROSS_IBTOOL_OUTPUT_BUDGET_H

// The limit for everything that one run writes.

#include <cstddef>

namespace output {

const size_t MaxOutputSize = 256 * 1024 * 1024;

class Budget {
public:
  explicit Budget(size_t limit = MaxOutputSize) : left(limit) {}

  // False, and nothing is taken, if a file of this size is over the limit.
  bool take(size_t size) {
    if (size > left)
      return false;
    left -= size;
    return true;
  }

private:
  size_t left;
};

} // namespace output

#endif // OSXCROSS_IBTOOL_OUTPUT_BUDGET_H
