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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "extract/extractor.h"

#include <numeric>

#include "test-framework/test.h"

namespace {

std::string show(const std::vector<unsigned> &counts) {
  std::string text;

  for (unsigned count : counts)
    text += std::to_string(count) + " ";

  return text;
}

} // unnamed namespace

TEST("threads are shared in proportion to the data, one at least") {
  CHECK_EQ(show(extract::splitThreads({1000, 200}, 5)), "4 1 ");
  CHECK_EQ(show(extract::splitThreads({100, 100}, 4)), "2 2 ");
  CHECK_EQ(show(extract::splitThreads({100}, 7)), "7 ");
  // 5 extra threads split 3.57 / 0.71 / 0.71: floors 3, 0, 0, and the two
  // left over go to the largest remainders (the two small tarballs).
  CHECK_EQ(show(extract::splitThreads({1000, 200, 200}, 8)), "4 2 2 ");
}

TEST("every tarball gets a thread, and the sum is the number of threads") {
  const std::vector<std::vector<uint64_t> > cases = {
      {1000, 200, 200}, {5, 1}, {0, 0, 0}, {1, 1, 1, 1, 1}, {900, 1, 1},
      {10000, 9999, 1, 0}};

  for (const std::vector<uint64_t> &sizes : cases) {
    for (unsigned threads = 1; threads <= 20; threads++) {
      ut::Context context(std::to_string(sizes.size()) + " tarballs, " +
                          std::to_string(threads) + " threads");
      std::vector<unsigned> counts = extract::splitThreads(sizes, threads);
      REQUIRE(counts.size() == sizes.size());
      unsigned sum = 0;

      for (unsigned count : counts) {
        CHECK(count >= 1);
        sum += count;
      }

      // With fewer threads than tarballs, each still gets one.
      CHECK_EQ(sum, std::max<unsigned>(threads,
                                       static_cast<unsigned>(sizes.size())));
    }
  }
}

TEST("the largest tarball does not get fewer threads than a smaller one") {
  std::vector<unsigned> counts =
      extract::splitThreads({100, 5000, 700, 700, 20}, 12);
  CHECK(counts[1] >= counts[2]);
  CHECK(counts[2] >= counts[0]);
  CHECK(counts[0] >= counts[4]);
  CHECK(extract::splitThreads({}, 4).empty());
}
