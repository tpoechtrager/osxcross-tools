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
#ifndef OSXCROSS_COMMON_TESTS_HARNESS_FAILING_H
#define OSXCROSS_COMMON_TESTS_HARNESS_FAILING_H

// A source whose reads start to fail after some number of them, to test that
// a reader passes the failure of its input on.

#include <atomic>
#include <string>

#include "common/formats/archive/source.h"

namespace harness {

class FailingSource : public archive::Source {
public:
  // The first 'good' reads work; every read after them fails.
  FailingSource(const archive::Source &base, size_t good)
      : base(base), good(good), reads(0) {}

  uint64_t size() const override { return base.size(); }

  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override {
    if (reads++ >= good) {
      error = "read failed (test)";
      return false;
    }

    return base.read(offset, buffer, size, error);
  }

  size_t count() const { return reads; }

private:
  const archive::Source &base;
  size_t good;
  mutable std::atomic<size_t> reads;
};

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_FAILING_H
