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

#ifndef XC_SDK_GEN_EXTRACT_THREADS_H
#define XC_SDK_GEN_EXTRACT_THREADS_H

// How many threads to use when the user did not say (-j), and how much memory
// the run needs for a number of threads. An explicit -j is never changed; the
// default is the number of processors, lowered only if the memory that is
// available, or that the process can address, would not be enough.

#include <cstddef>
#include <cstdint>

#include "extract/extractor.h"

namespace extract {

// The part of the available memory that a run may use: the rest is left to
// the system and the other programs, and the available memory may shrink
// while the program runs (the page cache counts as available).
const unsigned UsableMemoryPercent = 80;

// The memory that a run needs at most, in bytes. 'slots' is the number of
// threads that decode, read and compress together, 'tarballs' the number of
// tarballs that are written. It is the memory of one block of input for each
// tarball that is filled and two more for the pool, the index, and for each
// slot the state of an encoder, its block and the data that it is given
// (two chunks of 16 MiB); for gzip also the output buffers of the blocks. It
// was within 10% of what was measured with Xcode 27.3 for xz, and above the
// peak RSS for gz (see docs/limits.md).
uint64_t estimateMemory(unsigned slots, size_t tarballs, int level,
                        OutputFormat format = FORMAT_XZ);

// The smaller of the available memory and the memory that the process can
// address (platform::getProcessMemoryLimit()); 0 for either one means that it
// is not known. 0 if both are 0.
uint64_t usableMemory(uint64_t availableBytes, uint64_t processBytes);

struct ThreadChoice {
  ThreadChoice()
      : threads(1), estimate(0), limit(0), reduced(false),
        processLimited(false) {}

  unsigned threads;
  uint64_t estimate; // for 'threads'
  uint64_t limit;    // what may be used (0 if the memory is not known)
  bool reduced;      // fewer than the processors
  bool processLimited; // the process limit is the smaller one of the two
};

// The largest number of threads, at most 'cpus' and at least 1, whose
// estimate fits into UsableMemoryPercent of usableMemory(availableBytes,
// processBytes). If neither is known, all 'cpus' threads are used.
ThreadChoice chooseThreads(unsigned cpus, uint64_t availableBytes,
                           size_t tarballs, int level,
                           OutputFormat format = FORMAT_XZ,
                           uint64_t processBytes = 0);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_THREADS_H
