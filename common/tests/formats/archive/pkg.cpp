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

#include "common/formats/archive/pkg.h"

#include <cstdio>

#include "common/base/util/bytes.h"
#include "common/tests/harness/xar-fixtures.h"
#include "test-framework/test.h"

namespace {

// A cpio archive in the portable ASCII format (odc) with empty directories.
std::string makeCpio(const std::vector<std::string> &names) {
  std::string out;

  for (size_t i = 0; i <= names.size(); ++i) {
    const std::string name = i < names.size() ? names[i] : "TRAILER!!!";
    char header[80];
    snprintf(header, sizeof(header),
             "070707%06o%06o%06o%06o%06o%06o%06o%011o%06o%011o", 0,
             static_cast<unsigned>(i + 1), i == names.size() ? 0 : 040755u, 0,
             0, 1, 0, 0, static_cast<unsigned>(name.size() + 1), 0);
    out += header;
    out += name;
    out += '\0';
  }

  return out;
}

std::string directory(const std::string &name, const std::string &inner) {
  return "<file id=\"d" + name + "\"><name>" + name +
         "</name><type>directory</type>" + inner + "</file>";
}

} // unnamed namespace

TEST("the Payload members of components are found in table order") {
  const std::string payload = makeCpio({"."});
  const std::string table =
      harness::makeFileElement("1", "Payload", 0, payload) +
      directory("a.pkg", harness::makeFileElement("2", "Payload", 0, payload)) +
      // A product inside a product.
      directory("c.pkg",
                directory("d.pkg",
                          harness::makeFileElement("3", "Payload", 0,
                                                   payload))) +
      directory("e.pkg", harness::makeFileElement(
                             "4", "LargeSegmentedPayload", 0, payload)) +
      // Not components: other directory names and other member names.
      directory("b", harness::makeFileElement("5", "Payload", 0, payload)) +
      directory("f.pkg.old",
                harness::makeFileElement("6", "Payload", 0, payload)) +
      directory("g.pkg",
                directory("Resources",
                          harness::makeFileElement("7", "Payload", 0,
                                                   payload))) +
      harness::makeFileElement("8", "Scripts", 0, payload);
  const util::Bytes data = util::toBytes(harness::makeXar(table, payload));
  archive::MemorySource source(data);
  archive::XarReader reader;
  std::string error;
  REQUIRE(reader.open(source, error));
  const std::vector<const archive::XarFile *> found =
      archive::findPayloads(reader);
  REQUIRE(found.size() == 4u);
  CHECK_EQ(found[0]->path, "Payload");
  CHECK_EQ(found[1]->path, "a.pkg/Payload");
  CHECK_EQ(found[2]->path, "c.pkg/d.pkg/Payload");
  CHECK_EQ(found[3]->path, "e.pkg/LargeSegmentedPayload");
}

TEST("the pbz streams of all codecs are payloads") {
  for (const char *magic : {"pbzx", "pbzz", "pbze", "pbz4", "pbzb"}) {
    const util::Bytes data = util::toBytes(std::string(magic) + "rest");
    CHECK(archive::probePayload(archive::MemorySource(data)) ==
          archive::PAYLOAD_PBZX);
  }

  const util::Bytes other = util::toBytes("pbzy rest");
  CHECK(archive::probePayload(archive::MemorySource(other)) ==
        archive::PAYLOAD_UNKNOWN);
}

TEST("a plain cpio payload is listed, and the visitor can stop early") {
  const std::string payload = makeCpio({".", "./a", "./a/b"});
  const util::Bytes data = util::toBytes(harness::makeXar(
      harness::makeFileElement("1", "Payload", 0, payload), payload));
  archive::MemorySource source(data);
  archive::XarReader reader;
  std::string error;
  REQUIRE(reader.open(source, error));
  std::vector<std::string> names;
  REQUIRE(archive::listPayload(
      reader, reader.files()[0],
      [&names](const std::string &name) {
        names.push_back(name);
        return true;
      },
      error));
  CHECK_EQ(names.size(), 3u);
  CHECK_EQ(names[2], "./a/b");

  names.clear();
  REQUIRE(archive::listPayload(
      reader, reader.files()[0],
      [&names](const std::string &name) {
        names.push_back(name);
        return names.size() < 2;
      },
      error));
  CHECK_EQ(names.size(), 2u);
}

TEST("payloads that are not cpio archives or are cut off fail") {
  std::string error;
  const std::string text = "not a cpio archive";
  util::Bytes data = util::toBytes(harness::makeXar(
      harness::makeFileElement("1", "Payload", 0, text), text));
  archive::MemorySource source(data);
  archive::XarReader reader;
  REQUIRE(reader.open(source, error));
  const auto none = [](const std::string &) { return true; };
  CHECK(!archive::listPayload(reader, reader.files()[0], none, error));
  CHECK_CONTAINS(error, "is not a cpio archive");

  const std::string cut = makeCpio({".", "./x"}).substr(0, 100);
  data = util::toBytes(harness::makeXar(
      harness::makeFileElement("1", "Payload", 0, cut), cut));
  archive::MemorySource cutSource(data);
  archive::XarReader cutReader;
  REQUIRE(cutReader.open(cutSource, error));
  CHECK(!archive::listPayload(cutReader, cutReader.files()[0], none, error));
}
