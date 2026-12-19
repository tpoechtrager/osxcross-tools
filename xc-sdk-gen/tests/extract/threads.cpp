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

#include "extract/threads.h"

#include "test-framework/test.h"

namespace {

// The available memory at which exactly 'threads' threads fit.
uint64_t memoryFor(unsigned threads, size_t tarballs, int level) {
  const uint64_t estimate = extract::estimateMemory(threads, tarballs, level);
  // The limit is 80% of it, rounded down to a hundredth.
  return (estimate * 100 + extract::UsableMemoryPercent - 1) /
             extract::UsableMemoryPercent + 100;
}

} // unnamed namespace

TEST("the memory estimate grows with the threads, the tarballs and the level") {
  CHECK(extract::estimateMemory(2, 9, 5) > extract::estimateMemory(1, 9, 5));
  CHECK(extract::estimateMemory(8, 9, 5) > extract::estimateMemory(8, 1, 5));
  CHECK(extract::estimateMemory(8, 9, 9) > extract::estimateMemory(8, 9, 5));
  CHECK(extract::estimateMemory(8, 9, 5) > extract::estimateMemory(8, 9, 0));

  // Xcode 27.3 with 9 tarballs: 1.4 GB at -j8 was measured, 0.5 GB at -j1.
  const uint64_t j8 = extract::estimateMemory(8, 9, 5);
  const uint64_t j1 = extract::estimateMemory(1, 9, 5);
  CHECK(j8 > (1100u << 20) && j8 < (1700u << 20));
  CHECK(j1 > (400u << 20) && j1 < (700u << 20));
}

TEST("all processors are used when the memory is enough or not known") {
  extract::ThreadChoice choice = extract::chooseThreads(32, 0, 9, 5);
  CHECK_EQ(choice.threads, 32u);
  CHECK(!choice.reduced);
  CHECK_EQ(choice.limit, static_cast<uint64_t>(0));

  const uint64_t plenty = static_cast<uint64_t>(256) << 30;
  choice = extract::chooseThreads(32, plenty, 9, 5);
  CHECK_EQ(choice.threads, 32u);
  CHECK(!choice.reduced);
  CHECK_EQ(choice.estimate, extract::estimateMemory(32, 9, 5));
  CHECK(choice.limit > choice.estimate);
}

TEST("the threads are lowered until the estimate fits into 80% of the memory") {
  for (unsigned wanted : {1u, 2u, 7u, 11u, 31u}) {
    ut::Context context(std::to_string(wanted) + " threads");
    const uint64_t memory = memoryFor(wanted, 9, 5);
    extract::ThreadChoice choice = extract::chooseThreads(32, memory, 9, 5);
    CHECK_EQ(choice.threads, wanted);
    CHECK(choice.reduced);
    CHECK(choice.estimate <= choice.limit || wanted == 1);
    CHECK(choice.limit <= memory / 100 * 80);

    // A little less memory: one thread fewer.
    if (wanted > 1) {
      const uint64_t less = memory - (memory / 100 * 20) / 4;
      choice = extract::chooseThreads(32, less, 9, 5);
      CHECK(choice.threads <= wanted);
    }
  }

  // Exactly at the edge, and a byte below it (limit = available / 100 * 80).
  uint64_t edge = memoryFor(11, 9, 5);
  CHECK_EQ(extract::chooseThreads(32, edge, 9, 5).threads, 11u);
  uint64_t low = (extract::estimateMemory(11, 9, 5) - 1) / 80 * 100 - 100;
  CHECK(extract::chooseThreads(32, low, 9, 5).threads < 11u);
}

TEST("there is at least one thread, and never more than the processors") {
  // Almost no memory: one thread, also if that is too much.
  extract::ThreadChoice choice = extract::chooseThreads(32, 1u << 20, 9, 5);
  CHECK_EQ(choice.threads, 1u);
  CHECK(choice.reduced);
  CHECK(choice.estimate > choice.limit);

  choice = extract::chooseThreads(1, 1u << 20, 9, 5);
  CHECK_EQ(choice.threads, 1u);
  CHECK(!choice.reduced);

  choice = extract::chooseThreads(0, 0, 9, 5);
  CHECK_EQ(choice.threads, 1u);

  // The processors are the bound, however much memory there is.
  choice = extract::chooseThreads(4, static_cast<uint64_t>(1) << 40, 9, 5);
  CHECK_EQ(choice.threads, 4u);

  // A higher level needs more memory: fewer threads.
  const uint64_t memory = static_cast<uint64_t>(6) << 30;
  CHECK(extract::chooseThreads(32, memory, 9, 9).threads <
        extract::chooseThreads(32, memory, 9, 0).threads);
}

TEST("a smaller process limit bounds the threads, 0 means none") {
  const uint64_t plenty = static_cast<uint64_t>(256) << 30;
  const uint64_t two = static_cast<uint64_t>(2) << 30;

  CHECK_EQ(extract::usableMemory(0, 0), static_cast<uint64_t>(0));
  CHECK_EQ(extract::usableMemory(plenty, 0), plenty);
  CHECK_EQ(extract::usableMemory(0, two), two);
  CHECK_EQ(extract::usableMemory(plenty, two), two);
  CHECK_EQ(extract::usableMemory(two, plenty), two);

  // The 32-bit case: 32 processors, 2 GiB of address space, much memory.
  extract::ThreadChoice choice =
      extract::chooseThreads(32, plenty, 9, 5, extract::FORMAT_XZ, two);
  CHECK(choice.processLimited);
  CHECK(choice.reduced);
  CHECK(choice.threads < 32u && choice.threads > 1u);
  CHECK(choice.estimate <= choice.limit);
  CHECK(choice.limit <= two / 100 * 80);
  CHECK(extract::estimateMemory(choice.threads + 1, 9, 5) > choice.limit);

  // The available memory is the smaller one: not limited by the process.
  choice = extract::chooseThreads(32, two, 9, 5, extract::FORMAT_XZ, plenty);
  CHECK(!choice.processLimited);

  // Only the process limit is known.
  choice = extract::chooseThreads(32, 0, 9, 5, extract::FORMAT_XZ, two);
  CHECK(choice.processLimited);
  CHECK(choice.threads < 32u);

  // No limit of the process: as before.
  choice = extract::chooseThreads(32, plenty, 9, 5, extract::FORMAT_XZ, 0);
  CHECK(!choice.processLimited);
  CHECK_EQ(choice.threads, 32u);
}
