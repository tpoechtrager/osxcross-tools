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

#include "common/formats/extract/segments.h"

#include <map>
#include <memory>
#include <set>

namespace unpack {

namespace {

// The runs of segments by the header offsets of their entries.
struct Runs {
  struct Run {
    uint64_t total;
    uint64_t last; // the header offset of the last segment
  };

  Runs() : scanned(false) {}

  bool scanned;
  std::map<uint64_t, Run> firsts;
  std::set<uint64_t> others; // the segments after the first
};

class RunScanner : public archive::CpioHandler {
public:
  RunScanner(Runs &runs, uint64_t segmentSize)
      : runs(runs), segmentSize(segmentSize), first(0), open(false) {}

  Action entry(const archive::CpioEntry &e) override {
    if (open && continues(e)) {
      Runs::Run &run = runs.firsts[first];

      if (run.total == 0)
        run.total = segmentSize;

      run.total += e.size;
      run.last = e.headerOffset;
      runs.others.insert(e.headerOffset);
    } else {
      first = e.headerOffset;
    }

    previous = e;
    // Only a full segment can be followed by another one.
    open = e.isRegular() && e.nlink <= 1 && e.size == segmentSize;
    return SKIP_DATA;
  }

private:
  bool continues(const archive::CpioEntry &e) const {
    return e.isRegular() && e.nlink <= 1 && e.size > 0 &&
           e.size <= segmentSize && e.name == previous.name &&
           e.mode == previous.mode && e.uid == previous.uid &&
           e.gid == previous.gid && e.mtime == previous.mtime &&
           (e.ino != previous.ino || e.dev != previous.dev);
  }

  Runs &runs;
  uint64_t segmentSize;
  uint64_t first;
  bool open;
  archive::CpioEntry previous;
};

class Joiner : public archive::CpioHandler {
public:
  Joiner(const Runs &runs, archive::CpioHandler &inner)
      : runs(runs), inner(inner), last(0), action(SKIP_DATA), inRun(false) {}

  Action entry(const archive::CpioEntry &e) override {
    if (inRun && runs.others.count(e.headerOffset) != 0)
      return action;

    const auto run = runs.firsts.find(e.headerOffset);
    joined = e;
    inRun = run != runs.firsts.end();
    last = e.headerOffset;

    if (inRun) {
      joined.size = run->second.total;
      last = run->second.last;
    }

    action = inner.entry(joined);
    return action;
  }

  bool data(const archive::CpioEntry &, const uint8_t *bytes,
            size_t size) override {
    return inner.data(joined, bytes, size);
  }

  bool entryEnd(const archive::CpioEntry &e) override {
    if (inRun && e.headerOffset != last)
      return true;

    inRun = false;
    return inner.entryEnd(joined);
  }

private:
  const Runs &runs;
  archive::CpioHandler &inner;
  archive::CpioEntry joined;
  uint64_t last;
  Action action;
  bool inRun;
};

} // unnamed namespace

CpioFeed joinSegments(const CpioFeed &feed, uint64_t segmentSize) {
  const std::shared_ptr<Runs> runs(new Runs);

  return [feed, segmentSize, runs](archive::CpioHandler &handler,
                                   std::string &error) {
    if (!runs->scanned) {
      RunScanner scanner(*runs, segmentSize);

      if (!feed(scanner, error))
        return false;

      runs->scanned = true;
    }

    Joiner joiner(*runs, handler);
    return feed(joiner, error);
  };
}

} // namespace unpack
