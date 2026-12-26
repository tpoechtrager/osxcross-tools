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


#include "common/base/util/cksum.h"

#include <string>
#include <algorithm>

#include "test-framework/test.h"

namespace {

uint32_t cksum(const std::string &data, size_t piece) {
  util::PosixCksum sum;

  for (size_t done = 0; done < data.size(); done += piece)
    sum.update(reinterpret_cast<const uint8_t *>(data.data()) + done,
               std::min(piece, data.size() - done));

  return sum.finish();
}

} // unnamed namespace

// The values were printed by cksum of GNU coreutils.
TEST("PosixCksum gives what cksum prints") {
  CHECK_EQ(cksum("", 1), 4294967295u);
  CHECK_EQ(cksum("a", 1), 1220704766u);
  CHECK_EQ(cksum("123456789", 4), 930766865u);
  CHECK_EQ(cksum("hello\n", 6), 3015617425u);
  CHECK_EQ(cksum(std::string(100000, 'x'), 33), 1627735810u);
}
