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

#include "common/formats/archive/cpio-links.h"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

#include "common/crypto/builtin/sha.h"
#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

archive::CpioEntry regular(const std::string &name, uint64_t size,
                           uint64_t ino, uint32_t nlink, uint64_t offset,
                           uint64_t dev = 7) {
  archive::CpioEntry entry;
  entry.name = name;
  entry.mode = 0100644;
  entry.size = size;
  entry.ino = ino;
  entry.dev = dev;
  entry.nlink = nlink;
  entry.headerOffset = offset;
  return entry;
}

// The names, joined, for a short comparison.
std::string joined(const std::vector<std::string> *names) {
  std::string text;

  if (names == nullptr)
    return "-";

  for (const std::string &name : *names)
    text += (text.empty() ? "" : ",") + name;

  return text;
}

// "read write defer others" of an action as text.
std::string show(const archive::CpioLinkAction &action) {
  return std::string(action.readData ? "R" : "-") +
         (action.writeHere ? "W" : "-") + (action.defer ? "D" : "-") + " " +
         joined(action.others);
}

// Which paths of the second pass are wanted: the predicate of a test.
typedef bool (*Wanted)(const std::string &name);

bool everything(const std::string &) { return true; }
bool inDir(const std::string &name, const char *dir) {
  return name.compare(0, 5, dir) == 0;
}

bool inDirA(const std::string &name) { return inDir(name, "dirA/"); }
bool inDirB(const std::string &name) { return inDir(name, "dirB/"); }
bool inDirC(const std::string &name) { return inDir(name, "dirC/"); }

std::string withoutDot(const std::string &name) {
  return name.compare(0, 2, "./") == 0 ? name.substr(2) : name;
}

// Reads the entries of an archive, without their data.
class Entries : public archive::CpioHandler {
public:
  Action entry(const archive::CpioEntry &e) override {
    entries.push_back(e);
    return SKIP_DATA;
  }

  std::vector<archive::CpioEntry> entries;
};

// The second pass: collects the files that the actions describe.
class Writer : public archive::CpioHandler {
public:
  Writer(const archive::CpioLinks &links, Wanted wanted)
      : links(links), wanted(wanted), reading(false) {}

  Action entry(const archive::CpioEntry &e) override {
    reading = false;
    const std::string name = withoutDot(e.name);

    if (!e.isRegular())
      return SKIP_DATA;

    action = links.action(e, wanted(name));
    current = name;

    if (action.defer) {
      deferredNames.insert(name);
      return SKIP_DATA;
    }

    reading = action.readData;
    content.clear();
    return reading ? READ_DATA : SKIP_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *bytes,
            size_t size) override {
    content.insert(content.end(), bytes, bytes + size);
    return true;
  }

  bool entryEnd(const archive::CpioEntry &) override {
    if (!reading)
      return true;

    if (action.writeHere)
      files[current] = content;

    if (action.others != nullptr) {
      for (const std::string &other : *action.others)
        files[withoutDot(other)] = content;
    }

    return true;
  }

  const archive::CpioLinks &links;
  Wanted wanted;
  archive::CpioLinkAction action;
  std::string current;
  bool reading;
  Bytes content;
  std::map<std::string, Bytes> files;
  std::set<std::string> deferredNames;
};

// The expectation: "path TAB size TAB sha256" for each file of the tree.
std::map<std::string, std::pair<size_t, std::string> > parseExpected(
    const Bytes &expected) {
  std::map<std::string, std::pair<size_t, std::string> > files;
  std::istringstream stream(std::string(expected.begin(), expected.end()));
  std::string line;

  while (std::getline(stream, line)) {
    const size_t first = line.find('\t');
    const size_t second = line.find('\t', first + 1);
    files[line.substr(0, first)] = std::make_pair(
        static_cast<size_t>(
            std::stoul(line.substr(first + 1, second - first - 1))),
        line.substr(second + 1));
  }

  return files;
}

std::string sha256(const Bytes &data) {
  crypto::builtin::Sha256 sha;
  sha.update(data.data(), data.size());
  uint8_t digest[crypto::builtin::Sha256::DigestSize];
  sha.finish(digest);
  static const char Digits[] = "0123456789abcdef";
  std::string hex;

  for (uint8_t byte : digest) {
    hex += Digits[byte >> 4];
    hex += Digits[byte & 15];
  }

  return hex;
}

bool feedAll(archive::CpioReader &reader, const Bytes &data, size_t piece,
             std::string &error) {
  for (size_t pos = 0; pos < data.size(); pos += piece) {
    if (!reader.feed(data.data() + pos, std::min(piece, data.size() - pos),
                     error))
      return false;
  }

  return true;
}

} // unnamed namespace

TEST("a link group with the data in every link has no special handling") {
  archive::CpioLinks links(10, 10);
  std::string error;
  REQUIRE(links.note(regular("a", 5, 1, 2, 0), true, error));
  REQUIRE(links.note(regular("b", 5, 1, 2, 100), true, error));
  REQUIRE(links.finish(error));
  CHECK(links.groups().empty());
  CHECK_EQ(show(links.action(regular("a", 5, 1, 2, 0), true)), "RW- -");
  CHECK_EQ(show(links.action(regular("b", 5, 1, 2, 100), true)), "RW- -");
  CHECK_EQ(show(links.action(regular("b", 5, 1, 2, 100), false)), "--- -");
}

TEST("the data with the last link goes to the links before it") {
  // newc: x and y come first and have no data, z has it.
  archive::CpioLinks links(10, 10);
  std::string error;
  REQUIRE(links.note(regular("dirA/x", 0, 9, 3, 0), true, error));
  REQUIRE(links.note(regular("dirB/y", 0, 9, 3, 200), true, error));
  REQUIRE(links.note(regular("dirB/z", 40, 9, 3, 400), true, error));
  REQUIRE(links.finish(error));
  REQUIRE(links.groups().size() == 1);
  CHECK_EQ(links.groups()[0].carrier, 400u);
  CHECK_EQ(joined(&links.groups()[0].names), "dirA/x,dirB/y");
  CHECK_EQ(show(links.action(regular("dirA/x", 0, 9, 3, 0), true)),
           "--D -");
  CHECK_EQ(show(links.action(regular("dirB/y", 0, 9, 3, 200), true)),
           "--D -");
  CHECK_EQ(show(links.action(regular("dirB/z", 40, 9, 3, 400), true)),
           "RW- dirA/x,dirB/y");
}

TEST("the data with the first or a middle link goes to the others") {
  for (int carrier = 0; carrier < 3; carrier++) {
    ut::Context context("the data is with link " + std::to_string(carrier));
    archive::CpioLinks links(10, 10);
    std::string error;
    std::vector<archive::CpioEntry> entries;

    for (int i = 0; i < 3; i++)
      entries.push_back(regular("p" + std::to_string(i), i == carrier ? 9 : 0,
                                4, 3, 100 * static_cast<uint64_t>(i)));

    for (const archive::CpioEntry &e : entries)
      REQUIRE(links.note(e, true, error));

    REQUIRE(links.finish(error));

    for (int i = 0; i < 3; i++) {
      std::string others;

      for (int j = 0; j < 3; j++) {
        if (j != carrier && i == carrier)
          others += (others.empty() ? "" : ",") + std::string("p") +
                    std::to_string(j);
      }

      CHECK_EQ(show(links.action(entries[i], true)),
               i == carrier ? "RW- " + others : "--D -");
    }
  }
}

TEST("links that have no data in any link are empty files") {
  archive::CpioLinks links(10, 10);
  std::string error;
  REQUIRE(links.note(regular("a", 0, 1, 2, 0), true, error));
  REQUIRE(links.note(regular("b", 0, 1, 2, 100), true, error));
  REQUIRE(links.finish(error));
  CHECK(links.groups().empty());
  CHECK_EQ(show(links.action(regular("a", 0, 1, 2, 0), true)), "RW- -");
  CHECK_EQ(show(links.action(regular("b", 0, 1, 2, 100), true)), "RW- -");
}

TEST("links and files that are not links are left alone") {
  archive::CpioLinks links(10, 10);
  std::string error;
  archive::CpioEntry directory = regular("d", 0, 2, 2, 0);
  directory.mode = 040755;
  archive::CpioEntry link = regular("l", 3, 3, 2, 50);
  link.mode = 0120777;
  REQUIRE(links.note(directory, true, error));
  REQUIRE(links.note(link, true, error));
  // One link of a file whose partners are not in the archive, and a file
  // with one link.
  REQUIRE(links.note(regular("lone", 8, 5, 2, 100), true, error));
  REQUIRE(links.note(regular("single", 0, 6, 1, 150), true, error));
  REQUIRE(links.finish(error));
  CHECK_EQ(show(links.action(directory, true)), "RW- -");
  CHECK_EQ(show(links.action(link, true)), "RW- -");
  CHECK_EQ(show(links.action(regular("lone", 8, 5, 2, 100), true)), "RW- -");
  CHECK_EQ(show(links.action(regular("single", 0, 6, 1, 150), true)),
           "RW- -");
}

TEST("a carrier outside what is wanted is read for the links that are") {
  // The data is with a link that is not wanted (outside the subtree), and
  // two links without data are wanted, one before it and one after it.
  archive::CpioLinks links(10, 10);
  std::string error;
  REQUIRE(links.note(regular("in/a", 0, 3, 3, 0), true, error));
  REQUIRE(links.note(regular("out/b", 77, 3, 3, 100), false, error));
  REQUIRE(links.note(regular("in/c", 0, 3, 3, 200), true, error));
  // A link without data that is not wanted does not matter.
  REQUIRE(links.note(regular("out/d", 0, 3, 3, 300), false, error));
  REQUIRE(links.finish(error));
  CHECK_EQ(show(links.action(regular("in/a", 0, 3, 3, 0), true)), "--D -");
  CHECK_EQ(show(links.action(regular("out/b", 77, 3, 3, 100), false)),
           "R-- in/a,in/c");
  CHECK_EQ(show(links.action(regular("in/c", 0, 3, 3, 200), true)), "--D -");
  // Not wanted and without data: nothing to do.
  CHECK_EQ(show(links.action(regular("out/d", 0, 3, 3, 300), false)),
           "--- -");
}

TEST("a group tells the size of the data and the metadata of its links") {
  archive::CpioLinks links(10, 10);
  std::string error;
  archive::CpioEntry first = regular("in/a", 0, 3, 3, 0);
  first.mode = 0100640;
  first.mtime = 1111;
  archive::CpioEntry carrier = regular("in/b", 77, 3, 3, 100);
  carrier.mtime = 2222;
  archive::CpioEntry last = regular("in/c", 0, 3, 3, 200);
  last.mode = 0100755;
  last.mtime = 3333;
  REQUIRE(links.note(first, true, error));
  REQUIRE(links.note(carrier, true, error));
  REQUIRE(links.note(last, true, error));
  REQUIRE(links.finish(error));
  REQUIRE(links.groups().size() == 1u);
  const archive::CpioLinkGroup &group = links.groups()[0];
  CHECK_EQ(group.size, 77u);
  CHECK_EQ(group.carrier, 100u);
  CHECK_EQ(joined(&group.names), "in/a,in/c");
  REQUIRE(group.modes.size() == 2u);
  CHECK_EQ(group.modes[0], 0100640u);
  CHECK_EQ(group.modes[1], 0100755u);
  REQUIRE(group.mtimes.size() == 2u);
  CHECK_EQ(group.mtimes[0], 1111u);
  CHECK_EQ(group.mtimes[1], 3333u);

  // The carrier gets the group, the others do not.
  CHECK(links.action(carrier, true).group == &group);
  CHECK(links.action(first, true).group == nullptr);
  CHECK(links.action(regular("x", 1, 9, 1, 400), true).group == nullptr);

  uint64_t size = 5;
  uint64_t offset = 7;
  CHECK(links.getDeferredSize(first, size));
  CHECK_EQ(size, 77u);
  CHECK(links.getDeferredCarrier(first, offset));
  CHECK_EQ(offset, 100u);
  CHECK(links.getDeferredCarrier(last, offset));
  CHECK_EQ(offset, 100u);
  CHECK(!links.getDeferredCarrier(carrier, offset));
  CHECK(!links.getDeferredCarrier(regular("x", 0, 9, 1, 400), offset));
  size = 0;
  CHECK(links.getDeferredSize(last, size));
  CHECK_EQ(size, 77u);
  // Not for the carrier, nor for an entry that is not in a group.
  CHECK(!links.getDeferredSize(carrier, size));
  CHECK(!links.getDeferredSize(regular("x", 0, 9, 1, 400), size));
}

TEST("only the links that are wanted have their metadata kept") {
  archive::CpioLinks links(10, 10);
  std::string error;
  archive::CpioEntry wanted = regular("in/a", 0, 3, 3, 0);
  wanted.mtime = 5;
  REQUIRE(links.note(wanted, true, error));
  REQUIRE(links.note(regular("out/b", 9, 3, 3, 100), false, error));
  REQUIRE(links.note(regular("out/c", 0, 3, 3, 200), false, error));
  REQUIRE(links.finish(error));
  REQUIRE(links.groups().size() == 1u);
  CHECK_EQ(joined(&links.groups()[0].names), "in/a");
  CHECK_EQ(links.groups()[0].mtimes.size(), 1u);
  uint64_t size = 0;
  CHECK(!links.getDeferredSize(regular("out/c", 0, 3, 3, 200), size));
}

TEST("groups are told apart by device and inode") {
  archive::CpioLinks links(10, 10);
  std::string error;
  REQUIRE(links.note(regular("a", 5, 1, 2, 0, 1), true, error));
  REQUIRE(links.note(regular("b", 0, 1, 2, 100, 2), true, error));
  REQUIRE(links.finish(error));
  // The same inode on another device is another file, with nothing to copy.
  CHECK(links.groups().empty());
  CHECK_EQ(show(links.action(regular("b", 0, 1, 2, 100, 2), true)), "RW- -");
}

TEST("links without data next to several links with data are an error") {
  archive::CpioLinks links(10, 10);
  std::string error;
  REQUIRE(links.note(regular("x", 4, 1, 3, 0), true, error));
  REQUIRE(links.note(regular("y", 4, 1, 3, 100), true, error));
  REQUIRE(links.note(regular("z", 0, 1, 3, 200), true, error));
  CHECK(!links.finish(error));
  CHECK_CONTAINS(error, "z is a hard link without data");

  // Also when the link without data comes first.
  archive::CpioLinks first(10, 10);
  REQUIRE(first.note(regular("z", 0, 1, 3, 0), true, error));
  REQUIRE(first.note(regular("x", 4, 1, 3, 100), true, error));
  REQUIRE(first.note(regular("y", 4, 1, 3, 200), false, error));
  CHECK(!first.finish(error));

  // Not wanted: nobody asks for the file of that path.
  archive::CpioLinks other(10, 10);
  REQUIRE(other.note(regular("x", 4, 1, 3, 0), true, error));
  REQUIRE(other.note(regular("y", 4, 1, 3, 100), true, error));
  REQUIRE(other.note(regular("z", 0, 1, 3, 200), false, error));
  CHECK(other.finish(error));
}

TEST("the number of groups and of names is limited") {
  std::string error;
  archive::CpioLinks groups(2, 100);
  REQUIRE(groups.note(regular("a", 1, 1, 2, 0), true, error));
  REQUIRE(groups.note(regular("b", 1, 2, 2, 10), true, error));
  // A link of a known group needs no new group.
  REQUIRE(groups.note(regular("c", 0, 2, 2, 20), true, error));
  CHECK(!groups.note(regular("d", 1, 3, 2, 30), true, error));
  CHECK_CONTAINS(error, "more hard-linked files");

  archive::CpioLinks names(100, 2);
  REQUIRE(names.note(regular("a", 1, 1, 3, 0), true, error));
  REQUIRE(names.note(regular("b", 0, 1, 3, 10), true, error));
  REQUIRE(names.note(regular("c", 0, 1, 3, 20), true, error));
  // Links that are not wanted keep no name.
  REQUIRE(names.note(regular("d", 0, 1, 3, 30), false, error));
  CHECK(!names.note(regular("e", 0, 1, 3, 40), true, error));
  CHECK_CONTAINS(error, "more hard links without data");
}

// The archives of GNU cpio and bsdtar (odc, newc, crc) and small ones for the
// conventions that no tool writes, read by CpioReader in two passes. The
// files that the actions make must be those that cpio and bsdtar extract
// (tests/scripts/fixtures/cpiolinks.py).
TEST("the links of real archives give the files that the tools extract") {
  struct {
    const char *name;
    Wanted wanted;
  } const selections[] = {{"everything", everything},
                          {"dirA", inDirA},
                          {"dirB", inDirB},
                          {"dirC", inDirC}};
  size_t checked = 0;

  for (const harness::Case &entry : harness::loadCases("cpiolinks")) {
    for (const auto &selection : selections) {
      ut::Context context(entry.name + ", " + selection.name);

      for (size_t piece : {size_t(1 << 20), size_t(37)}) {
        // First pass.
        Entries first;
        archive::CpioReader reader(first);
        reader.start(0);
        std::string error;
        REQUIRE(feedAll(reader, entry.input, piece, error));
        CHECK(reader.finished());

        archive::CpioLinks links(100, 100);

        for (const archive::CpioEntry &e : first.entries)
          REQUIRE(links.note(e, selection.wanted(withoutDot(e.name)), error));

        if (!links.finish(error)) {
          // The archive that has links with and without data: refused when
          // a wanted link has none.
          CHECK(!entry.ok);
          CHECK_CONTAINS(error, "is a hard link without data");
          continue;
        }

        if (!entry.ok) {
          // The links without data are not wanted in this selection.
          CHECK(selection.wanted != everything && selection.wanted != inDirB);
          continue;
        }

        // Second pass.
        Writer second(links, selection.wanted);
        archive::CpioReader again(second);
        again.start(0);
        REQUIRE(feedAll(again, entry.input, piece, error));
        const auto expected = parseExpected(entry.expected);
        size_t wanted = 0;

        for (const auto &file : expected) {
          if (!selection.wanted(file.first))
            continue;

          wanted++;
          const auto found = second.files.find(file.first);
          ut::Context path(file.first);
          REQUIRE(found != second.files.end());
          CHECK_EQ(found->second.size(), file.second.first);
          CHECK_EQ(sha256(found->second), file.second.second);
        }

        // Nothing was written that is not wanted.
        for (const auto &file : second.files)
          CHECK(selection.wanted(file.first));

        CHECK_EQ(second.files.size(), wanted);
        checked++;
      }
    }
  }

  CHECK(checked > 50);
}
