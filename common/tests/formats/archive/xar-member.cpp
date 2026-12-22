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

#include "common/formats/archive/xar-member.h"

#include <algorithm>

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/range.h"
#include "test-framework/test.h"

// XAR archives made here with a stored zlib table and members that are
// stored or in a stored zlib stream, with checksums from crypto::hash().

namespace {

std::string storeZlib(const std::string &data) {
  std::string out("\x78\x01", 2);
  REQUIRE(data.size() < 65535);
  const size_t piece = data.size();
  out += '\x01';
  out += static_cast<char>(piece & 0xff);
  out += static_cast<char>(piece >> 8);
  out += static_cast<char>(~piece & 0xff);
  out += static_cast<char>((~piece >> 8) & 0xff);
  out += data;
  uint32_t a = 1, b = 0;

  for (unsigned char c : data) {
    a = (a + c) % 65521;
    b = (b + a) % 65521;
  }

  const uint32_t adler = (b << 16) | a;

  for (int shift = 24; shift >= 0; shift -= 8)
    out += static_cast<char>((adler >> shift) & 0xff);

  return out;
}

std::string sha1Hex(const std::string &data) {
  return util::toHex(crypto::hash(crypto::SHA1, util::toBytes(data)));
}

struct Member {
  std::string name, type, content;
  std::string id, link; // <file id> and <type link>
  bool zlib;
  // What the table says about the member.
  std::string archivedSum, extractedSum;
};

std::string tocOf(std::vector<Member> &members, std::string &heap) {
  std::string toc = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><xar><toc>";

  for (Member &m : members) {
    toc += "<file id=\"" + m.id + "\"><name>" + m.name + "</name><type";
    toc += m.link.empty() ? ">" : " link=\"" + m.link + "\">";
    toc += m.type + "</type>";

    if (!m.content.empty() || m.zlib) {
      const std::string stored = m.zlib ? storeZlib(m.content) : m.content;
      const std::string archived =
          m.archivedSum.empty() ? sha1Hex(stored) : m.archivedSum;
      const std::string extracted =
          m.extractedSum.empty() ? sha1Hex(m.content) : m.extractedSum;
      toc += "<data><offset>" + std::to_string(heap.size()) + "</offset>" +
             "<size>" + std::to_string(m.content.size()) + "</size>" +
             "<length>" + std::to_string(stored.size()) + "</length>" +
             "<encoding style=\"" +
             (m.zlib ? "application/x-gzip" : "application/octet-stream") +
             "\"/><extracted-checksum style=\"sha1\">" + extracted +
             "</extracted-checksum><archived-checksum style=\"sha1\">" +
             archived + "</archived-checksum></data>";
      heap += stored;
    }

    toc += "</file>";
  }

  return toc + "</toc></xar>";
}

// The header: "xar!", its size (28), the version (1), the lengths of the
// compressed and the decoded table and the checksum algorithm (0, none; the
// reader checks the table only if the table has a <checksum>).
std::vector<uint8_t> makeArchive(std::vector<Member> members) {
  std::string heap;
  const std::string toc = tocOf(members, heap);
  const std::string compressed = storeZlib(toc);
  const util::Bytes magic = util::toBytes("xar!");
  std::vector<uint8_t> out(magic.begin(), magic.end());
  const uint8_t fixed[] = {0, 28, 0, 1};
  out.insert(out.end(), fixed, fixed + sizeof(fixed));

  for (uint64_t value : {static_cast<uint64_t>(compressed.size()),
                         static_cast<uint64_t>(toc.size())}) {
    for (int shift = 56; shift >= 0; shift -= 8)
      out.push_back(static_cast<uint8_t>(value >> shift));
  }

  out.insert(out.end(), 4, 0);
  out.insert(out.end(), compressed.begin(), compressed.end());
  out.insert(out.end(), heap.begin(), heap.end());
  return out;
}

Member makeMember(const std::string &name, const std::string &content,
                  bool zlib) {
  Member m;
  m.name = name;
  m.type = "file";
  m.content = content;
  m.zlib = zlib;
  m.id = name;
  return m;
}

class Report : public archive::MemberReport {
public:
  void checked(const std::string &what) override { done.push_back(what); }
  void notChecked(const std::string &what) override { skipped.push_back(what); }

  std::vector<std::string> done, skipped;
};

bool has(const std::vector<std::string> &list, const std::string &text) {
  return std::find(list.begin(), list.end(), text) != list.end();
}

} // unnamed namespace

TEST("a stored and a compressed member pass the checks and are reported") {
  const std::vector<uint8_t> data = makeArchive(
      {makeMember("s", "stored content", false),
       makeMember("z", "compressed content", true)});
  archive::MemorySource source(data);
  archive::XarReader reader;
  std::string error;
  REQUIRE(reader.open(source, error));
  Report report;
  archive::MemberChecks checks;
  checks.report = &report;
  REQUIRE(archive::checkMember(reader, source, reader.files()[0], checks,
                               error));
  CHECK(has(report.done, "checksum of the member (sha1)"));
  REQUIRE(archive::checkMember(reader, source, reader.files()[1], checks,
                               error));
  CHECK(has(report.done, "checksum of the stored member (sha1)"));
  CHECK(has(report.done, "checksum of the decoded member (sha1)"));

  compress::MemorySink sink;
  REQUIRE(archive::readMember(reader, reader.files()[1], sink, checks, error));
  CHECK_EQ(util::toString(sink.bytes), "compressed content");
}

TEST("a damaged member is refused, and without verify it is not checked") {
  Member stored = makeMember("s", "stored content", false);
  stored.archivedSum = sha1Hex("other");
  stored.extractedSum = stored.archivedSum;
  Member zlib = makeMember("z", "compressed content", true);
  zlib.extractedSum = sha1Hex("other");
  const std::vector<uint8_t> data = makeArchive({stored, zlib});
  archive::MemorySource source(data);
  archive::XarReader reader;
  std::string error;
  REQUIRE(reader.open(source, error));
  archive::MemberChecks checks;

  CHECK(!archive::checkMember(reader, source, reader.files()[0], checks,
                              error));
  CHECK_CONTAINS(error, "the sha1 of 's' does not match the table of "
                        "contents: the file is damaged");
  CHECK(!archive::checkMember(reader, source, reader.files()[1], checks,
                              error));
  CHECK_CONTAINS(error, "the sha1 of the decoded content of 'z' does not "
                        "match the table of contents");

  Report report;
  checks.verify = false;
  checks.report = &report;
  CHECK(archive::checkMember(reader, source, reader.files()[0], checks,
                             error));
  CHECK(archive::checkMember(reader, source, reader.files()[1], checks,
                             error));
  CHECK(report.done.empty());
  CHECK(has(report.skipped, "checksum of the member"));
}

TEST("hard links find their data, strictly for extraction") {
  Member original = makeMember("a", "data", false);
  original.id = "1";
  original.type = "hardlink";
  original.link = "original";
  Member second = makeMember("b", "", false);
  second.id = "2";
  second.type = "hardlink";
  second.link = "1";
  Member dangling = makeMember("c", "", false);
  dangling.id = "3";
  dangling.type = "hardlink";
  dangling.link = "9";
  Member selfLink = makeMember("d", "", false);
  selfLink.id = "4";
  selfLink.type = "hardlink";
  selfLink.link = "4";
  Member viaLink = makeMember("e", "", false);
  viaLink.id = "5";
  viaLink.type = "hardlink";
  viaLink.link = "2";
  const std::vector<uint8_t> data =
      makeArchive({original, second, dangling, selfLink, viaLink});
  archive::MemorySource source(data);
  archive::XarReader reader;
  std::string error;
  REQUIRE(reader.open(source, error));
  const std::vector<archive::XarFile> &files = reader.files();
  REQUIRE(files.size() == 5u);

  CHECK_EQ(archive::findLinkData(reader, files[0]), &files[0]);
  CHECK_EQ(archive::findLinkData(reader, files[1]), &files[0]);
  CHECK(archive::findLinkData(reader, files[2]) == nullptr);
  CHECK_EQ(archive::findStrictLinkData(reader, files[0], error), &files[0]);
  CHECK_EQ(archive::findStrictLinkData(reader, files[1], error), &files[0]);
  CHECK(archive::findStrictLinkData(reader, files[2], error) == nullptr);
  CHECK_CONTAINS(error, "refers to an entry that does not exist");
  CHECK(archive::findStrictLinkData(reader, files[3], error) == nullptr);
  CHECK_CONTAINS(error, "does not refer to the original of a regular file");
  // A link to a link is not data.
  CHECK(archive::findStrictLinkData(reader, files[4], error) == nullptr);
  // The listing lookup follows it one step, without checking.
  CHECK_EQ(archive::findLinkData(reader, files[4]), &files[1]);

  // Two entries with the id of the link make it ambiguous.
  Member twin = makeMember("t", "x", false);
  twin.id = "1";
  const std::vector<uint8_t> twins =
      makeArchive({original, twin, second});
  archive::MemorySource twinSource(twins);
  archive::XarReader twinReader;
  REQUIRE(twinReader.open(twinSource, error));
  CHECK(archive::findStrictLinkData(twinReader, twinReader.files()[2],
                                    error) == nullptr);
  CHECK_CONTAINS(error, "an id that two entries have");
}

TEST("copyRange and hashRange work on a part of a source") {
  const std::string text = "0123456789abcdef";
  const util::Bytes bytes = util::toBytes(text);
  archive::MemorySource source(bytes);
  compress::MemorySink sink;
  std::string error;
  REQUIRE(archive::copyRange(source, 4, 6, sink, error));
  CHECK_EQ(util::toString(sink.bytes), "456789");
  CHECK(!archive::copyRange(source, 10, 7, sink, error));

  std::string digest;
  REQUIRE(archive::hashRange(source, 4, 6, false, digest, error));
  CHECK_EQ(digest, sha1Hex("456789"));
  REQUIRE(archive::hashRange(source, 0, 0, true, digest, error));
  CHECK_EQ(digest, util::toHex(crypto::hash(crypto::SHA256, util::Bytes())));
}
