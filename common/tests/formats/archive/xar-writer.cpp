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

#include "common/formats/archive/xar-writer.h"

#include "common/base/util/bytes.h"
#include "common/base/util/text.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/xar.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string sha1(const std::string &data) {
  const util::Bytes digest = crypto::hash(crypto::SHA1, util::toBytes(data));
  return util::toHex(digest.data(), digest.size());
}

// <file> with a stored member of 'content'.
xml::Element addFile(archive::XarWriter &writer, const std::string &name,
                     const std::string &content) {
  const archive::XarStored stored{content.size(), content.size(),
                                  "application/octet-stream", sha1(content),
                                  sha1(content)};
  xml::Element file = archive::makeXarElement("file");
  file.attributes.push_back({"id", name});
  file.children.push_back(archive::makeXarData(
      "data", stored, writer.addData(util::toBytes(content))));
  file.children.push_back(archive::makeXarElement("type", "file"));
  file.children.push_back(archive::makeXarElement("name", name));
  return file;
}

xml::Element rootWith(const std::vector<xml::Element> &files) {
  xml::Element toc = archive::makeXarElement("toc");
  toc.children = files;
  xml::Element root = archive::makeXarElement("xar");
  root.children.push_back(toc);
  return root;
}

class LimitedSink : public compress::Sink {
public:
  explicit LimitedSink(size_t limit) : left(limit) {}

  bool write(const uint8_t *, size_t size) override {
    if (size > left)
      return false;

    left -= size;
    return true;
  }

  size_t left;
};

} // unnamed namespace

TEST("an archive of XarWriter is read back") {
  archive::XarWriter writer;
  std::vector<xml::Element> files;
  files.push_back(addFile(writer, "a", "first"));
  files.push_back(addFile(writer, "empty", ""));
  files.push_back(addFile(writer, "c", "third member"));
  std::string error;
  REQUIRE(writer.prepare(rootWith(files), "2023-11-14T22:13:20", error));
  compress::MemorySink sink;
  REQUIRE(writer.write(sink, error));

  archive::MemorySource source(sink.bytes);
  archive::XarReader reader;
  REQUIRE(reader.open(source, error));
  REQUIRE(reader.files().size() == 3);

  for (const char *name : {"a", "empty", "c"}) {
    const archive::XarFile *file = reader.find(name);
    REQUIRE(file != nullptr);
    compress::MemorySink content;
    REQUIRE(reader.readData(*file, content, error));
    CHECK_EQ(sha1(util::toString(content.bytes)), file->archivedChecksum);
  }

  // The header, the checksum of the table and the offsets, parsed again.
  const std::string path = ut::tmpDir() + "/written.xar";
  REQUIRE(ut::writeFile(path, util::toString(sink.bytes)));
  harness::runPython(R"(
import hashlib, struct, sys, zlib
import xml.etree.ElementTree as E
d = open(sys.argv[1], 'rb').read()
magic, size, version, packed, unpacked, alg = struct.unpack('>4sHHQQI', d[:28])
assert (magic, size, version, alg) == (b'xar!', 28, 1, 1)
toc = zlib.decompress(d[28:28 + packed])
assert len(toc) == unpacked
heap = d[28 + packed:]
assert heap[:20] == hashlib.sha1(d[28:28 + packed]).digest()
root = E.fromstring(toc).find('toc')
assert [e.tag for e in root][:2] == ['creation-time', 'checksum']
assert root.find('creation-time').text == '2023-11-14T22:13:20'
assert root.find('checksum/offset').text == '0'
assert root.find('checksum/size').text == '20'
offsets = [int(f.find('data/offset').text) for f in root.findall('file')]
assert offsets == [20, 25, 25]
assert heap[20:] == b'firstthird member'
)",
                     {path});
}

TEST("XarWriter refuses a member of another size than announced") {
  archive::XarWriter writer;
  writer.addData(3, [](compress::Sink &output, std::string &) {
    return output.write(reinterpret_cast<const uint8_t *>("ab"), 2);
  });
  std::string error;
  REQUIRE(writer.prepare(rootWith({}), "x", error));
  compress::MemorySink sink;
  CHECK(!writer.write(sink, error));
  CHECK_EQ(error, "a member does not have the announced size");
}

TEST("XarWriter passes on failures of a member and of the output") {
  archive::XarWriter writer;
  writer.addData(1, [](compress::Sink &, std::string &error) {
    error = "cannot read the file";
    return false;
  });
  std::string error;
  REQUIRE(writer.prepare(rootWith({}), "x", error));
  compress::MemorySink sink;
  CHECK(!writer.write(sink, error));
  CHECK_EQ(error, "cannot read the file");
  LimitedSink full(10);
  CHECK(!writer.write(full, error));
  CHECK_EQ(error, "cannot write the output");
}

TEST("XarWriter needs a finished table with a <toc>") {
  archive::XarWriter writer;
  std::string error;
  compress::MemorySink sink;
  CHECK(!writer.write(sink, error));
  CHECK(!writer.prepare(archive::makeXarElement("xar"), "x", error));
  CHECK_EQ(error, "the table of contents has no <toc>");
  CHECK(!writer.write(sink, error));
  CHECK(sink.bytes.empty());
}

TEST("XarWriter refuses a table that cannot be read again") {
  archive::XarWriter writer;
  xml::Element file = archive::makeXarElement("file");
  file.children.push_back(
      archive::makeXarElement("name", std::string(65u << 20, 'n')));
  std::string error;
  CHECK(!writer.prepare(rootWith({file}), "x", error));
  CHECK(error.find("more than the 67108864 that can be read") !=
        std::string::npos);
}

TEST("formatXarTime writes a time in UTC") {
  CHECK_EQ(archive::formatXarTime(0), "1970-01-01T00:00:00");
  CHECK_EQ(archive::formatXarTime(1700000000), "2023-11-14T22:13:20");
}

TEST("XarWriter refuses a table that XarReader cannot take") {
  xml::Element inner;
  bool hasInner = false;

  for (unsigned i = 0; i <= archive::MaxXarDepth; ++i) {
    xml::Element file = archive::makeXarElement("file");
    file.children.push_back(archive::makeXarElement("name", "d"));

    if (hasInner)
      file.children.push_back(inner);

    inner = file;
    hasInner = true;
  }

  xml::Element toc = archive::makeXarElement("toc");
  toc.children.push_back(inner);
  xml::Element xar = archive::makeXarElement("xar");
  xar.children.push_back(toc);
  archive::XarWriter writer;
  std::string error;
  CHECK(!writer.prepare(xar, "2026-01-02T03:04:05", error));
  CHECK_CONTAINS(error, "nested too deep");
}
