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

#include "common/formats/archive/aar.h"

#include <algorithm>
#include <set>
#include <sstream>

#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

// What the Python reader found: one line of the expectation.
struct Expected {
  Expected() : header(0), data(0), size(0), mode(0), uid(0), gid(0) {}

  uint64_t header, data, size;
  uint32_t mode, uid, gid;
  char type;
  std::string mtime; // "-" or "seconds.nanoseconds"
  std::string path;
  std::string link;
  std::string cluster; // "-" or a number
  bool hasData;
};

struct Listing {
  Listing() : end(0) {}

  std::vector<Expected> entries;
  uint64_t end; // the length of the stream
};

Listing parseListing(const Bytes &text) {
  Listing listing;
  std::istringstream lines(std::string(text.begin(), text.end()));
  std::string line;

  while (std::getline(lines, line)) {
    if (line.compare(0, 4, "end ") == 0) {
      listing.end = std::stoull(line.substr(4));
      continue;
    }

    std::vector<std::string> fields;
    std::string field;
    size_t from = 0;

    // Empty fields (the link of most entries) count.
    for (;;) {
      size_t tab = line.find('\t', from);

      if (tab == std::string::npos) {
        fields.push_back(line.substr(from));
        break;
      }

      fields.push_back(line.substr(from, tab - from));
      from = tab + 1;
    }

    REQUIRE(fields.size() == 12);
    Expected e;
    e.header = std::stoull(fields[0]);
    e.data = std::stoull(fields[1]);
    e.size = std::stoull(fields[2]);
    e.type = fields[3][0];
    e.mode = static_cast<uint32_t>(std::stoul(fields[4], nullptr, 8));
    e.uid = static_cast<uint32_t>(std::stoul(fields[5]));
    e.gid = static_cast<uint32_t>(std::stoul(fields[6]));
    e.mtime = fields[7];
    e.path = fields[8];
    e.link = fields[9];
    e.cluster = fields[10];
    e.hasData = fields[11] == "1";
    listing.entries.push_back(e);
  }

  return listing;
}

// Records what the reader reports. 'mode' decides what happens with data.
class Recorder : public archive::AarHandler {
public:
  enum Mode { READ_ALL, SKIP_ALL, READ_REGULAR, STOP_AT };

  Recorder(Mode mode, size_t stopAt = 0)
      : mode(mode), stopAt(stopAt), dataCalls(0), ends(0), failData(false),
        failEnd(false) {}

  Action entry(const archive::AarEntry &e) override {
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

  bool data(const archive::AarEntry &, const uint8_t *bytes,
            size_t size) override {
    dataCalls++;
    received.back().insert(received.back().end(), bytes, bytes + size);
    return !failData;
  }

  bool entryEnd(const archive::AarEntry &) override {
    ends++;
    return !failEnd;
  }

  Mode mode;
  size_t stopAt;
  std::vector<archive::AarEntry> entries;
  std::vector<Bytes> received;
  size_t dataCalls;
  size_t ends;
  bool failData;
  bool failEnd;
};

// Feeds the input in pieces of 'piece' bytes (0: all at once), from 'from',
// and tells the reader that the stream is complete.
bool feedAll(archive::AarReader &reader, const Bytes &input, size_t from,
             size_t piece, std::string &error) {
  size_t pos = from;

  if (piece == 0)
    piece = input.size() - from + 1;

  while (pos < input.size()) {
    size_t size = std::min(piece, input.size() - pos);

    if (!reader.feed(input.data() + pos, size, error))
      return false;

    pos += size;
  }

  return reader.finish(error);
}

std::string mtimeText(const archive::AarEntry &e) {
  if (!e.hasMtime)
    return "-";

  return std::to_string(e.mtimeSeconds) + "." +
         std::to_string(e.mtimeNanoseconds);
}

void checkEntries(const std::vector<archive::AarEntry> &entries,
                  const Listing &listing, size_t first) {
  REQUIRE(entries.size() + first <= listing.entries.size());

  for (size_t i = 0; i < entries.size(); i++) {
    const Expected &want = listing.entries[first + i];
    const archive::AarEntry &got = entries[i];
    ut::Context context(want.path.substr(0, 100));
    CHECK_EQ(got.path, want.path);
    CHECK_EQ(got.link, want.link);
    CHECK_EQ(got.headerOffset, want.header);
    CHECK_EQ(got.dataOffset, want.data);
    CHECK_EQ(got.size, want.size);
    CHECK_EQ(got.type, static_cast<uint8_t>(want.type));
    CHECK_EQ(got.mode, want.mode);
    CHECK_EQ(got.uid, want.uid);
    CHECK_EQ(got.gid, want.gid);
    CHECK_EQ(mtimeText(got), want.mtime);
    CHECK_EQ(got.hasHardLinkCluster ? std::to_string(got.hardLinkCluster)
                                    : std::string("-"),
             want.cluster);
    CHECK_EQ(got.hasData, want.hasData);
  }
}

// The data that was delivered must be the bytes of the stream where the
// listing says that the data of the entry is.
void checkData(const Recorder &recorder, const Bytes &input,
               const Listing &listing, size_t first, bool regularOnly) {
  for (size_t i = 0; i < recorder.entries.size(); i++) {
    const Expected &want = listing.entries[first + i];
    ut::Context context(want.path.substr(0, 100));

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

const size_t Pieces[] = {0, 1, 2, 3, 5, 6, 7, 13, 64, 75, 76, 77, 109, 110,
                         111, 4096, 65535, 65536};

} // unnamed namespace

// The listings come from a reader in Python that is separate from the code
// that is tested (tests/scripts/fixtures/aar.py). The streams are written by
// a small writer, one of them with the bytes of the records at the start of
// Xcode_27.3.aea.
TEST("the Apple Archive reader matches the reference on the fixtures") {
  std::vector<harness::Case> cases = harness::loadCases("aar");
  size_t good = 0;

  for (const harness::Case &entry : cases) {
    if (!entry.ok)
      continue;

    good++;
    Listing listing = parseListing(entry.expected);
    CHECK_EQ(listing.end, entry.input.size());

    for (size_t piece : Pieces) {
      ut::Context context(entry.name + ", pieces of " +
                          std::to_string(piece));
      Recorder recorder(Recorder::READ_ALL);
      archive::AarReader reader(recorder);
      std::string error;
      REQUIRE(feedAll(reader, entry.input, 0, piece, error));
      CHECK_EQ(recorder.entries.size(), listing.entries.size());
      checkEntries(recorder.entries, listing, 0);
      checkData(recorder, entry.input, listing, 0, false);
      CHECK_EQ(recorder.ends, recorder.entries.size());
      CHECK_EQ(reader.offset(), entry.input.size());
      CHECK(reader.atEntryBoundary());
    }
  }

  CHECK_EQ(good, 11u);
}

TEST("the Apple Archive reader skips data without delivering it") {
  std::vector<harness::Case> cases = harness::loadCases("aar");

  for (const harness::Case &entry : cases) {
    if (!entry.ok)
      continue;

    Listing listing = parseListing(entry.expected);

    for (size_t piece : {size_t(0), size_t(1), size_t(77), size_t(4096)}) {
      ut::Context context(entry.name + ", pieces of " +
                          std::to_string(piece));
      Recorder skip(Recorder::SKIP_ALL);
      archive::AarReader reader(skip);
      std::string error;
      REQUIRE(feedAll(reader, entry.input, 0, piece, error));
      CHECK_EQ(skip.dataCalls, 0u);
      CHECK_EQ(skip.entries.size(), listing.entries.size());
      checkEntries(skip.entries, listing, 0);
      CHECK_EQ(reader.offset(), entry.input.size());

      // Only the regular files.
      Recorder regular(Recorder::READ_REGULAR);
      archive::AarReader second(regular);
      REQUIRE(feedAll(second, entry.input, 0, piece, error));
      checkEntries(regular.entries, listing, 0);
      checkData(regular, entry.input, listing, 0, true);
    }
  }
}

TEST("the Apple Archive reader starts at the offset of any record") {
  std::vector<harness::Case> cases = harness::loadCases("aar");

  for (const harness::Case &entry : cases) {
    if (!entry.ok)
      continue;

    Listing listing = parseListing(entry.expected);

    for (size_t first = 0; first < listing.entries.size();
         first += 1 + listing.entries.size() / 12) {
      for (size_t piece : {size_t(0), size_t(5), size_t(100)}) {
        ut::Context context(entry.name + ", from " +
                            listing.entries[first].path.substr(0, 80) +
                            ", pieces of " + std::to_string(piece));
        Recorder recorder(Recorder::READ_ALL);
        archive::AarReader reader(recorder);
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

TEST("the Apple Archive reader stops when the handler asks for it") {
  std::vector<harness::Case> cases = harness::loadCases("aar");

  for (const harness::Case &entry : cases) {
    if (!entry.ok)
      continue;

    Listing listing = parseListing(entry.expected);

    if (listing.entries.size() < 3)
      continue;

    ut::Context context(entry.name);
    Recorder recorder(Recorder::STOP_AT, 2);
    archive::AarReader reader(recorder);
    std::string error;
    REQUIRE(feedAll(reader, entry.input, 0, 11, error));
    CHECK(reader.stopped());
    CHECK_EQ(recorder.entries.size(), 2u);
    // The reader only counts after that: nothing else is reported.
    CHECK_EQ(reader.offset(), entry.input.size());
  }
}

TEST("the Apple Archive reader refuses the invalid streams") {
  std::vector<harness::Case> cases = harness::loadCases("aar");
  size_t invalid = 0;

  for (const harness::Case &entry : cases) {
    if (entry.ok)
      continue;

    invalid++;

    for (size_t piece : {size_t(0), size_t(1), size_t(7), size_t(200)}) {
      ut::Context context(entry.name + ", pieces of " +
                          std::to_string(piece));
      Recorder recorder(Recorder::READ_ALL);
      archive::AarReader reader(recorder);
      std::string error;
      CHECK(!feedAll(reader, entry.input, 0, piece, error));
      CHECK(!error.empty());

      // It stays failed.
      uint8_t byte = 0;
      std::string again;
      CHECK(!reader.feed(&byte, 1, again));
      CHECK(!again.empty());
    }
  }

  CHECK_EQ(invalid, 23u);
}

// Every prefix of a stream is valid so far; the reader is between two
// entries exactly where an entry ends, and finish() accepts only there.
TEST("the Apple Archive reader is between entries where entries end") {
  std::vector<harness::Case> cases = harness::loadCases("aar");
  size_t checked = 0;

  for (const harness::Case &entry : cases) {
    if (!entry.ok || entry.input.size() > 3000)
      continue;

    Listing listing = parseListing(entry.expected);
    std::set<uint64_t> boundaries;
    boundaries.insert(listing.end);

    // Blobs after the data belong to the record, so an entry ends where the
    // next one starts.
    for (const Expected &e : listing.entries)
      boundaries.insert(e.header);

    for (size_t length = 0; length <= entry.input.size(); length++) {
      ut::Context context(entry.name + ", " + std::to_string(length) +
                          " bytes");
      Recorder recorder(Recorder::READ_ALL);
      archive::AarReader reader(recorder);
      std::string error;
      REQUIRE(reader.feed(entry.input.data(), length, error));
      bool boundary = boundaries.count(length) != 0;
      CHECK_EQ(reader.atEntryBoundary(), boundary);
      CHECK_EQ(reader.finish(error), boundary);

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

  CHECK(checked > 750);
}

TEST("the Apple Archive reader reports a failure of the handler") {
  std::vector<harness::Case> cases = harness::loadCases("aar");

  for (const harness::Case &entry : cases) {
    if (entry.name != "xcode-shape")
      continue;

    std::string error;
    Recorder data(Recorder::READ_ALL);
    data.failData = true;
    archive::AarReader first(data);
    CHECK(!feedAll(first, entry.input, 0, 0, error));
    CHECK_CONTAINS(error, "handler failed in the record at offset ");

    Recorder ends(Recorder::SKIP_ALL);
    ends.failEnd = true;
    archive::AarReader second(ends);
    CHECK(!feedAll(second, entry.input, 0, 0, error));
    CHECK_CONTAINS(error, "handler failed in the record at offset 0");
    CHECK_EQ(ends.entries.size(), 1u);
  }
}

// Changed bytes must never lead the reader out of its buffer; what it reads
// must be consistent.
TEST("the Apple Archive reader copes with any byte changed") {
  std::vector<harness::Case> cases = harness::loadCases("aar");

  for (const harness::Case &entry : cases) {
    if (entry.name != "other-fields")
      continue;

    for (size_t i = 0; i < entry.input.size(); i++) {
      for (uint8_t change : {uint8_t(0x01), uint8_t(0x80), uint8_t(0xff)}) {
        for (size_t piece : {size_t(0), size_t(3)}) {
          ut::Context context("byte " + std::to_string(i) + " xor " +
                              std::to_string(change));
          Bytes input = entry.input;
          input[i] ^= change;
          Recorder recorder(Recorder::READ_ALL);
          archive::AarReader reader(recorder);
          std::string error;

          if (feedAll(reader, input, 0, piece, error)) {
            CHECK_EQ(reader.offset(), input.size());
          } else {
            CHECK(!error.empty());
          }

          for (const archive::AarEntry &e : recorder.entries) {
            CHECK(e.dataOffset >= e.headerOffset + 6);
            CHECK(!e.path.empty());
          }
        }
      }
    }
  }
}

TEST("the Apple Archive reader reads the records of the real file") {
  std::vector<harness::Case> cases = harness::loadCases("aar");

  for (const harness::Case &entry : cases) {
    if (entry.name != "real-shape")
      continue;

    Recorder recorder(Recorder::SKIP_ALL);
    archive::AarReader reader(recorder);
    std::string error;
    REQUIRE(feedAll(reader, entry.input, 0, 0, error));
    REQUIRE(recorder.entries.size() == 2);
    const archive::AarEntry &directory = recorder.entries[0];
    CHECK_EQ(directory.path, "Xcode.app");
    CHECK(directory.isDirectory());
    CHECK_EQ(directory.mode, 040755u);
    CHECK_EQ(directory.headerOffset, 0u);
    CHECK_EQ(directory.dataOffset, 42u);
    const archive::AarEntry &file = recorder.entries[1];
    CHECK(file.isRegular());
    CHECK_EQ(file.size, 280768u);
    CHECK_EQ(file.mode, 0100755u);
    CHECK(!file.hasMtime);
    CHECK_EQ(file.dataOffset, 42u + 0xd7);
  }
}

TEST("the Apple Archive reader says that a record is too short") {
  for (const harness::Case &entry : harness::loadCases("aar")) {
    if (entry.name != "invalid-length-zero" &&
        entry.name != "invalid-length-five" &&
        entry.name != "invalid-bad-magic")
      continue;

    ut::Context context(entry.name);
    Recorder recorder(Recorder::READ_ALL);
    archive::AarReader reader(recorder);
    std::string error;
    CHECK(!feedAll(reader, entry.input, 0, 0, error));
    CHECK_CONTAINS(error, entry.name == "invalid-bad-magic" ? "not an Apple"
                                                            : "length");
  }
}

TEST("the Apple Archive reader refuses blobs that end behind 2^64") {
  // TYP1 'F', PATP "a", then blobs with sizes of 8 bytes before and after
  // the data.
  for (const char *place : {"before", "data", "after"}) {
    ut::Context context(place);
    const std::string name = place;
    const auto blob = [](const char *key, uint64_t length) {
      std::string field = std::string(key) + "C";

      for (int i = 0; i < 8; i++)
        field += static_cast<char>(length >> (i * 8));

      return field;
    };
    const uint64_t huge = ~uint64_t(0) - 4;
    std::string fields = std::string("TYP1F") + "PATP" +
                         std::string("\x01\x00", 2) + "a";
    fields += blob("XAT", name == "before" ? huge : 0);
    fields += blob("DAT", name == "data" ? huge : 0);
    fields += blob("ACL", name == "after" ? huge : 0);
    std::string record = "AA01";
    record += static_cast<char>(fields.size() + 6);
    record += '\0';
    record += fields;

    Recorder recorder(Recorder::READ_ALL);
    archive::AarReader reader(recorder);
    std::string error;
    reader.start(0);
    CHECK(!reader.feed(reinterpret_cast<const uint8_t *>(record.data()),
                       record.size(), error));
    CHECK_CONTAINS(error, "too large");
    CHECK(recorder.entries.empty());
  }
}
