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

#include "common/formats/package/component-import.h"

#include "common/base/util/bytes.h"
#include "common/formats/archive/source.h"
#include "common/formats/compress/sink.h"
#include "common/formats/package/component-package.h"
#include "common/tests/harness/xar-fixtures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string writePackageFile(const std::string &name,
                             const std::string &content) {
  const std::string path = ut::tmpDir() + "/" + name;
  REQUIRE(ut::writeFile(path, content));
  return path;
}

// A component package with a payload of the file "a".
std::string makeComponent() {
  const std::string root = ut::tmpDir() + "/import-root";
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root));
  REQUIRE(ut::writeFile(root + "/a", "hello\n"));
  package::Tree tree;
  std::string refusal, error;
  REQUIRE(package::collectTree(root, package::TreeRules(), tree, refusal,
                               error));
  package::ComponentSettings settings;
  settings.info.identifier = "org.example.t";
  settings.info.version = "1";
  settings.payload = &tree;
  platform::SignalBlock block;
  package::ComponentPackage component;
  REQUIRE(component.prepare(settings, ut::tmpDir(), block, error));
  archive::XarWriter writer;
  xml::Element toc = archive::makeXarElement("toc");
  uint64_t id = 1;
  component.addTo(writer, toc, id);
  xml::Element xar = archive::makeXarElement("xar");
  xar.children.push_back(toc);
  REQUIRE(writer.prepare(xar, "2026-01-02T03:04:05", error));
  compress::MemorySink sink;
  REQUIRE(writer.write(sink, error));
  return writePackageFile("component.pkg", util::toString(sink.bytes));
}

std::string makeInfo(const std::string &identifier, bool payload) {
  return "<?xml version=\"1.0\"?><pkg-info identifier=\"" + identifier +
         "\" version=\"1\" format-version=\"2\">" +
         (payload ? "<payload numberOfFiles=\"1\" installKBytes=\"0\"/>"
                  : "") +
         "</pkg-info>";
}

// The reason why the archive of these <file> elements and heap is refused.
std::string importError(const std::string &table, const std::string &heap) {
  const std::string path =
      writePackageFile("crafted.pkg", harness::makeXar(table, heap));
  package::ImportedComponent component;
  std::string error;
  CHECK(component.open(path, error) == package::IMPORT_FAILED);
  return error;
}

std::string infoElement(const std::string &info, size_t offset = 0) {
  return harness::makeFileElement("1", "PackageInfo", offset, info);
}

} // unnamed namespace

TEST("an imported component keeps its members under new numbers") {
  const std::string path = makeComponent();
  package::ImportedComponent component;
  std::string error;
  REQUIRE(component.open(path, error) == package::IMPORT_OK);
  CHECK_EQ(component.getInfo().identifier, "org.example.t");

  archive::XarWriter writer;
  xml::Element toc = archive::makeXarElement("toc");
  xml::Element directory = archive::makeXarElement("file");
  directory.attributes.push_back({"id", "1"});
  directory.children.push_back(
      archive::makeXarElement("type", "directory"));
  directory.children.push_back(archive::makeXarElement("name", "c.pkg"));
  uint64_t id = 2;
  component.addTo(writer, directory, id);
  CHECK_EQ(id, 5u);
  toc.children.push_back(directory);
  xml::Element xar = archive::makeXarElement("xar");
  xar.children.push_back(toc);
  REQUIRE(writer.prepare(xar, "2026-01-02T03:04:05", error));
  compress::MemorySink sink;
  REQUIRE(writer.write(sink, error));

  const archive::MemorySource source(sink.bytes);
  archive::XarReader reader;
  REQUIRE(reader.open(source, error));
  archive::FileSource original;
  archive::XarReader originalReader;
  REQUIRE(original.open(path, error));
  REQUIRE(originalReader.open(original, error));

  for (const archive::XarFile &member : originalReader.files()) {
    const archive::XarFile *copy = reader.find("c.pkg/" + member.path);
    REQUIRE(copy != nullptr);
    compress::MemorySink before, after;
    REQUIRE(originalReader.readData(member, before, error));
    REQUIRE(reader.readData(*copy, after, error));
    CHECK_EQ(util::toString(after.bytes), util::toString(before.bytes));
    CHECK_EQ(copy->archivedChecksum, member.archivedChecksum);
  }
}

TEST("a product archive is no component") {
  const std::string path = writePackageFile(
      "product.pkg",
      harness::makeXar(harness::makeFileElement("1", "Distribution", 0, "x"),
                       "x"));
  package::ImportedComponent component;
  std::string error;
  CHECK(component.open(path, error) == package::IMPORT_PRODUCT_ARCHIVE);
}

TEST("a component with missing, doubled or damaged members is refused") {
  const std::string info = makeInfo("org.example.t", false);
  CHECK_EQ(importError(harness::makeFileElement("1", "Bom", 0, "x"), "x"),
           "it is not a component package");

  const std::string payload = makeInfo("org.example.t", true);
  CHECK_EQ(importError(infoElement(payload), payload),
           "it names a payload but has no Bom or Payload");

  const std::string nameless = makeInfo("", false);
  CHECK_EQ(importError(infoElement(nameless), nameless),
           "its PackageInfo has no identifier");

  CHECK_EQ(importError(infoElement(info) +
                           harness::makeFileElement("2", "x", info.size(),
                                                    "a") +
                           harness::makeFileElement("3", "x",
                                                    info.size() + 1, "b"),
                       info + "ab"),
           "it has the member 'x' twice");
  CHECK_EQ(importError(infoElement(info) +
                           harness::makeFileElement("1", "x", info.size(),
                                                    "a"),
                       info + "a"),
           "its members are not numbered");
  CHECK_EQ(importError(infoElement(info) +
                           harness::makeFileElement("2", "..", info.size(),
                                                    "a"),
                       info + "a"),
           "it has a member with the name '..'");
  CHECK_EQ(importError(infoElement(info) +
                           harness::makeFileElement("2", "x", info.size(),
                                                    "a"),
                       info + "b"),
           "the sha1 of 'x' does not match the table of contents: the file "
           "is damaged");
}

TEST("names with separators and members of the wrong kind are refused") {
  const std::string info = makeInfo("org.example.t", false);
  CHECK_EQ(importError(infoElement(info) +
                           harness::makeFileElement("2", "../outside",
                                                    info.size(), "a"),
                       info + "a"),
           "it has a member with the name '../outside'");

  const std::string payload = makeInfo("org.example.t", true);
  CHECK_EQ(importError(infoElement(payload) +
                           "<file id=\"2\"><name>Bom</name>"
                           "<type>directory</type></file>"
                           "<file id=\"3\"><name>Payload</name>"
                           "<type>directory</type></file>",
                       payload),
           "it names a payload but has no Bom or Payload");
}
