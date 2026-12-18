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

#include "common/tests/harness/mutate.h"

namespace harness {

util::Bytes mutateBytes(const util::Bytes &input, std::mt19937 &random) {
  util::Bytes data = input;

  if (data.empty())
    return data;

  std::uniform_int_distribution<size_t> position(0, data.size() - 1);

  switch (random() % 4) {
  case 0:
    data.resize(position(random));
    break;
  case 1:
    data.insert(data.begin() + static_cast<ptrdiff_t>(position(random)),
                static_cast<uint8_t>(random()));
    break;
  default:
    for (unsigned n = 1 + random() % 8; n; --n)
      data[position(random)] = static_cast<uint8_t>(random());

    break;
  }

  return data;
}

} // namespace harness
