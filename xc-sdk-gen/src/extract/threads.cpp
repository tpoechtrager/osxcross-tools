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

#include "common/formats/compress/gzip.h"
#include "common/formats/compress/xz.h"

namespace extract {

uint64_t estimateMemory(unsigned slots, size_t tarballs, int level,
                        OutputFormat format) {
  const bool gz = format == FORMAT_GZ;
  const uint64_t block = gz ? compress::GzipBlockSize
                            : compress::xzBlockSize(level);
  // The output of a gzip block is as large as its input in the worst case.
  // It is held by the slot, and a finished block waits for the earlier ones
  // (measured: two blocks for each slot and one for each tarball and the
  // pool are enough).
  const uint64_t output = gz ? (2 * slots + tarballs + 2) * block : 0;
  return output + (tarballs + 2) * block + (60u << 20) +
         static_cast<uint64_t>(slots) *
             ((gz ? compress::gzipEncoderMemory(level)
                  : compress::xzEncoderMemory(level)) +
              block + (32u << 20));
}

uint64_t usableMemory(uint64_t availableBytes, uint64_t processBytes) {
  if (availableBytes == 0)
    return processBytes;

  if (processBytes == 0)
    return availableBytes;

  return std::min(availableBytes, processBytes);
}

ThreadChoice chooseThreads(unsigned cpus, uint64_t availableBytes,
                           size_t tarballs, int level, OutputFormat format,
                           uint64_t processBytes) {
  ThreadChoice choice;
  choice.threads = std::max(1u, cpus);

  const uint64_t usable = usableMemory(availableBytes, processBytes);
  choice.processLimited =
      processBytes != 0 &&
      (availableBytes == 0 || processBytes < availableBytes);

  if (usable != 0)
    choice.limit = usable / 100 * UsableMemoryPercent;

  choice.estimate = estimateMemory(choice.threads, tarballs, level, format);

  while (choice.limit != 0 && choice.threads > 1 &&
         choice.estimate > choice.limit) {
    choice.threads--;
    choice.estimate = estimateMemory(choice.threads, tarballs, level, format);
    choice.reduced = true;
  }

  return choice;
}

} // namespace extract
