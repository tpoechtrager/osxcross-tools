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

#include <algorithm>

#include "compress/xz.h"

namespace extract {

uint64_t estimateMemory(unsigned slots, size_t tarballs, int level) {
  const uint64_t block = compress::xzBlockSize(level);
  return (tarballs + 2) * block + (60u << 20) +
         static_cast<uint64_t>(slots) *
             (compress::xzEncoderMemory(level) + block + (32u << 20));
}

ThreadChoice chooseThreads(unsigned cpus, uint64_t availableBytes,
                           size_t tarballs, int level) {
  ThreadChoice choice;
  choice.threads = std::max(1u, cpus);

  if (availableBytes != 0)
    choice.limit = availableBytes / 100 * UsableMemoryPercent;

  choice.estimate = estimateMemory(choice.threads, tarballs, level);

  while (choice.limit != 0 && choice.threads > 1 &&
         choice.estimate > choice.limit) {
    choice.threads--;
    choice.estimate = estimateMemory(choice.threads, tarballs, level);
    choice.reduced = true;
  }

  return choice;
}

} // namespace extract
