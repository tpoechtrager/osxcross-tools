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

#include "common/formats/archive/cpio.h"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

// What the Python reader found: one line of the expectation.
struct Expected {
  uint64_t header, data, size, uid, gid, nlink, mtime, dev, ino, rdev;
  uint32_t mode;
  std::string name;
};

struct Listing {
  Listing() : end(0), hasEnd(false) {}

  std::vector<Expected> entries;
  uint64_t end; // the offset after the trailer
  bool hasEnd;
};

Listing parseListing(const Bytes &text) {
  Listing listing;
  std::istringstream lines(std::string(text.begin(), text.end()));
  std::string line;

  while (std::getline(lines, line)) {
    if (line.compare(0, 4, "end ") == 0) {
      if (line != "end none") {
        listing.end = std::stoull(line.substr(4));
        listing.hasEnd = true;
      }

      continue;
    }

    std::vector<std::string> fields;
    std::string field;
    std::istringstream stream(line);

    while (std::getline(stream, field, '\t'))
      fields.push_back(field);

    REQUIRE(fields.size() == 12);
    Expected e;
    e.header = std::stoull(fields[0]);
    e.data = std::stoull(fields[1]);
    e.size = std::stoull(fields[2]);
    e.mode = static_cast<uint32_t>(std::stoul(fields[3], nullptr, 8));
    e.uid = std::stoull(fields[4]);
    e.gid = std::stoull(fields[5]);
    e.nlink = std::stoull(fields[6]);
    e.mtime = std::stoull(fields[7]);
    e.dev = std::stoull(fields[8]);
    e.ino = std::stoull(fields[9]);
    e.rdev = std::stoull(fields[10]);
    e.name = fields[11];
    listing.entries.push_back(e);
  }

  return listing;
}

// Records what the reader reports. 'mode' decides what happens with data.
class Recorder : public archive::CpioHandler {
public:
  enum Mode { READ_ALL, SKIP_ALL, READ_REGULAR, STOP_AT };

  Recorder(Mode mode, size_t stopAt = 0)
      : mode(mode), stopAt(stopAt), dataCalls(0), ends(0), failData(false),
        failEnd(false) {}

  Action entry(const archive::CpioEntry &e) override {
    if (mode == STOP_AT && entries.size() == stopAt)
      return STOP;

    entries.push_back(e);
    received.push_back(Bytes());

    if (mode == SKIP_ALL)
      return SKIP_DATA;

    if (mode == READ_REGULAR && !e.isRegular())
      return SKIP_DATA;

    return READ_DATA;
  }

  bool data(const archive::CpioEntry &e, const uint8_t *bytes,
            size_t size) override {
    (void)e;
    dataCalls++;
    received.back().insert(received.back().end(), bytes, bytes + size);
    return !failData;
  }

  bool entryEnd(const archive::CpioEntry &e) override {
    (void)e;
    ends++;
    return !failEnd;
  }

  Mode mode;
  size_t stopAt;
  std::vector<archive::CpioEntry> entries;
  std::vector<Bytes> received;
  size_t dataCalls;
  size_t ends;
  bool failData;
  bool failEnd;
};

// Feeds the input in pieces of 'piece' bytes (0: all at once), from 'from'.
bool feedAll(archive::CpioReader &reader, const Bytes &input, size_t from,
             size_t piece, std::string &error) {
  size_t pos = from;

  if (piece == 0)
    piece = input.size() - from + 1;

  do {
    size_t size = std::min(piece, input.size() - pos);

    if (!reader.feed(input.data() + pos, size, error))
      return false;

    pos += size;
  } while (pos < input.size());

  return true;
}

void checkEntries(const std::vector<archive::CpioEntry> &entries,
                  const Listing &listing, size_t first) {
  REQUIRE(entries.size() + first <= listing.entries.size());

  for (size_t i = 0; i < entries.size(); i++) {
    const Expected &want = listing.entries[first + i];
    const archive::CpioEntry &got = entries[i];
    ut::Context context(want.name);
    CHECK_EQ(got.name, want.name);
    CHECK_EQ(got.headerOffset, want.header);
    CHECK_EQ(got.dataOffset, want.data);
    CHECK_EQ(got.size, want.size);
    CHECK_EQ(got.mode, want.mode);
    CHECK_EQ(got.uid, want.uid);
    CHECK_EQ(got.gid, want.gid);
    CHECK_EQ(got.nlink, want.nlink);
    CHECK_EQ(got.mtime, want.mtime);
    CHECK_EQ(got.dev, want.dev);
    CHECK_EQ(got.ino, want.ino);
    CHECK_EQ(got.rdev, want.rdev);
  }
}

// The data that was delivered must be the bytes of the archive where the
// listing says that the data of the entry is.
void checkData(const Recorder &recorder, const Bytes &input,
               const Listing &listing, size_t first, bool regularOnly) {
  for (size_t i = 0; i < recorder.entries.size(); i++) {
    const Expected &want = listing.entries[first + i];
    ut::Context context(want.name);

    if (regularOnly && !recorder.entries[i].isRegular()) {
      CHECK(recorder.received[i].empty());
      continue;
    }

    REQUIRE(want.data + want.size <= input.size());
    Bytes slice(input.begin() + static_cast<long>(want.data),
                input.begin() + static_cast<long>(want.data + want.size));
    CHECK(recorder.received[i] == slice);
  }
}

const size_t Pieces[] = {0, 1, 2, 3, 5, 7, 13, 64, 75, 76, 77, 109, 110,
                         111, 4096};

} // unnamed namespace

// The listings come from a reader in Python that was checked with "cpio -it"
// (tests/scripts/fixtures/cpio.py). The archives are written by GNU cpio and
// bsdtar (odc, newc, crc) and by a small writer.
TEST("the cpio reader matches the reference on the fixtures") {
  std::vector<harness::Case> cases = harness::loadCases("cpio");
  size_t good = 0;

  for (const harness::Case &entry : cases) {
    if (!entry.ok)
      continue;

    good++;
    Listing listing = parseListing(entry.expected);

    for (size_t piece : Pieces) {
      ut::Context context(entry.name + ", pieces of " +
                          std::to_string(piece));
      Recorder recorder(Recorder::READ_ALL);
      archive::CpioReader reader(recorder);
      std::string error;
      REQUIRE(feedAll(reader, entry.input, 0, piece, error));
      CHECK_EQ(recorder.entries.size(), listing.entries.size());
      checkEntries(recorder.entries, listing, 0);
      checkData(recorder, entry.input, listing, 0, false);
      CHECK_EQ(recorder.ends, recorder.entries.size());
      CHECK_EQ(reader.finished(), listing.hasEnd);
      CHECK_EQ(reader.offset(), entry.input.size());
    }
  }

  CHECK(good >= 10);
}

TEST("the cpio reader skips data without delivering it") {
  std::vector<harness::Case> cases = harness::loadCases("cpio");

  for (const harness::Case &entry : cases) {
    if (!entry.ok)
      continue;

    Listing listing = parseListing(entry.expected);

    for (size_t piece : {size_t(0), size_t(1), size_t(77), size_t(4096)}) {
      ut::Context context(entry.name + ", pieces of " +
                          std::to_string(piece));
      Recorder skip(Recorder::SKIP_ALL);
      archive::CpioReader reader(skip);
      std::string error;
      REQUIRE(feedAll(reader, entry.input, 0, piece, error));
      CHECK_EQ(skip.dataCalls, 0u);
      checkEntries(skip.entries, listing, 0);
      CHECK_EQ(skip.entries.size(), listing.entries.size());

      // Only the regular files.
      Recorder regular(Recorder::READ_REGULAR);
      archive::CpioReader second(regular);
      REQUIRE(feedAll(second, entry.input, 0, piece, error));
      checkEntries(regular.entries, listing, 0);
      checkData(regular, entry.input, listing, 0, true);
    }
  }
}

TEST("the cpio reader starts at the offset of any header") {
  std::vector<harness::Case> cases = harness::loadCases("cpio");

  for (const harness::Case &entry : cases) {
    if (!entry.ok)
      continue;

    Listing listing = parseListing(entry.expected);

    for (size_t first = 0; first < listing.entries.size();
         first += 1 + listing.entries.size() / 12) {
      for (size_t piece : {size_t(0), size_t(5), size_t(100)}) {
        ut::Context context(entry.name + ", from " +
                            listing.entries[first].name + ", pieces of " +
                            std::to_string(piece));
        Recorder recorder(Recorder::READ_ALL);
        archive::CpioReader reader(recorder);
        reader.start(listing.entries[first].header);
        CHECK_EQ(reader.offset(), listing.entries[first].header);
        std::string error;
        REQUIRE(feedAll(reader, entry.input, listing.entries[first].header,
                        piece, error));
        CHECK_EQ(recorder.entries.size(), listing.entries.size() - first);
        checkEntries(recorder.entries, listing, first);
        checkData(recorder, entry.input, listing, first, false);
        CHECK_EQ(reader.offset(), entry.input.size());
      }
    }
  }
}

TEST("the cpio reader stops when the handler asks for it") {
  std::vector<harness::Case> cases = harness::loadCases("cpio");

  for (const harness::Case &entry : cases) {
    if (!entry.ok)
      continue;

    Listing listing = parseListing(entry.expected);

    if (listing.entries.size() < 3)
      continue;

    ut::Context context(entry.name);
    Recorder recorder(Recorder::STOP_AT, 2);
    archive::CpioReader reader(recorder);
    std::string error;
    REQUIRE(feedAll(reader, entry.input, 0, 11, error));
    CHECK(reader.stopped());
    CHECK(!reader.finished());
    CHECK_EQ(recorder.entries.size(), 2u);
    // The reader only counts after that: nothing else is reported.
    CHECK_EQ(reader.offset(), entry.input.size());
  }
}

TEST("the cpio reader refuses the invalid archives") {
  std::vector<harness::Case> cases = harness::loadCases("cpio");
  size_t invalid = 0;

  for (const harness::Case &entry : cases) {
    if (entry.ok)
      continue;

    invalid++;

    for (size_t piece : {size_t(0), size_t(1), size_t(7), size_t(200)}) {
      ut::Context context(entry.name + ", pieces of " +
                          std::to_string(piece));
      Recorder recorder(Recorder::READ_ALL);
      archive::CpioReader reader(recorder);
      std::string error;
      CHECK(!feedAll(reader, entry.input, 0, piece, error));
      CHECK_CONTAINS(error, "cpio");

      // It stays failed.
      uint8_t byte = 0;
      std::string again;
      CHECK(!reader.feed(&byte, 1, again));
      CHECK(!again.empty());
    }
  }

  CHECK(invalid >= 8);
}

// Every prefix of an archive is valid so far; the reader is between two
// entries exactly where an entry ends.
TEST("the cpio reader is between entries where entries end") {
  std::vector<harness::Case> cases = harness::loadCases("cpio");
  size_t checked = 0;

  for (const harness::Case &entry : cases) {
    if (!entry.ok || entry.name.find("synthetic-") != 0 ||
        entry.input.size() > 2000)
      continue;

    Listing listing = parseListing(entry.expected);
    std::set<uint64_t> boundaries;
    boundaries.insert(0);
    uint64_t last = 0;

    for (const Expected &e : listing.entries) {
      last = e.data + e.size;
      boundaries.insert(last);
    }

    for (size_t length = 0; length <= entry.input.size(); length++) {
      ut::Context context(entry.name + ", " + std::to_string(length) +
                          " bytes");
      Recorder recorder(Recorder::READ_ALL);
      archive::CpioReader reader(recorder);
      std::string error;
      REQUIRE(reader.feed(entry.input.data(), length, error));

      if (length <= last)
        CHECK_EQ(reader.atEntryBoundary(), boundaries.count(length) != 0);

      // The entries that are complete were reported.
      size_t complete = 0;

      for (const Expected &e : listing.entries) {
        if (e.data + e.size <= length)
          complete++;
      }

      CHECK_EQ(recorder.ends, complete);
      checked++;
    }
  }

  CHECK(checked > 1000);
}

TEST("the cpio reader reports a failure of the handler") {
  std::vector<harness::Case> cases = harness::loadCases("cpio");

  for (const harness::Case &entry : cases) {
    if (entry.name != "synthetic-xip")
      continue;

    std::string error;
    Recorder data(Recorder::READ_ALL);
    data.failData = true;
    archive::CpioReader first(data);
    CHECK(!feedAll(first, entry.input, 0, 0, error));
    CHECK_CONTAINS(error, "handler");

    Recorder ends(Recorder::SKIP_ALL);
    ends.failEnd = true;
    archive::CpioReader second(ends);
    CHECK(!feedAll(second, entry.input, 0, 0, error));
    CHECK_CONTAINS(error, "handler");
    CHECK_EQ(ends.entries.size(), 1u);
  }
}

TEST("the cpio reader needs aligned starts in the new format") {
  std::vector<harness::Case> cases = harness::loadCases("cpio");

  for (const harness::Case &entry : cases) {
    if (entry.name != "gnu-cpio-newc")
      continue;

    Recorder recorder(Recorder::SKIP_ALL);
    archive::CpioReader reader(recorder);
    reader.start(2);
    std::string error;
    CHECK(!feedAll(reader, entry.input, 0, 0, error));
    CHECK_CONTAINS(error, "misaligned");
  }
}
