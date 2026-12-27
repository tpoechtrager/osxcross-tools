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

#include "common/formats/package/product-archive.h"

#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/formats/archive/source.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/sink.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// A component of one member with its name as content.
class NamedComponent : public package::Component {
public:
  explicit NamedComponent(const std::string &name) : name(name) {}

  const package::PackageInfo &getInfo() const override { return info; }

  void addTo(archive::XarWriter &writer, xml::Element &parent,
             uint64_t &nextId) const override {
    const archive::XarStored stored{name.size(), name.size(),
                                    "application/octet-stream", "", ""};
    parent.children.push_back(archive::makeXarFile(
        nextId++, "PackageInfo", stored,
        writer.addData(util::toBytes(name))));
  }

private:
  std::string name;
  package::PackageInfo info;
};

// A resource as findResources() returns it.
package::Resource makeResource(const std::string &name,
                               const std::string &file) {
  platform::FileInfo info;
  REQUIRE(platform::getFileInfo(file, true, info));
  return {name, file, info.device, info.file};
}

} // unnamed namespace

TEST("a product has its Distribution first and a folder for each component") {
  const NamedComponent a("a"), b("b");
  archive::XarWriter writer;
  xml::Element toc = archive::makeXarElement("toc");
  std::string error;
  REQUIRE(package::addProduct(writer, toc, "<installer-gui-script/>",
                              {{"a.pkg", &a}, {"b.pkg", &b}},
                              package::ProductFiles(), error));
  xml::Element xar = archive::makeXarElement("xar");
  xar.children.push_back(toc);
  REQUIRE(writer.prepare(xar, "2026-01-02T03:04:05", error));
  compress::MemorySink sink;
  REQUIRE(writer.write(sink, error));

  const archive::MemorySource source(sink.bytes);
  archive::XarReader reader;
  REQUIRE(reader.open(source, error));
  const char *const paths[] = {"Distribution", "b.pkg",
                               "b.pkg/PackageInfo", "a.pkg",
                               "a.pkg/PackageInfo"};
  REQUIRE(reader.files().size() == 5);

  for (size_t i = 0; i < 5; ++i)
    CHECK_EQ(reader.files()[i].path, paths[i]);

  CHECK_EQ(reader.files()[1].mode, 0700u);
  CHECK_EQ(reader.files()[1].user, "root");
  CHECK_EQ(reader.files()[1].mtime, 0);
  compress::MemorySink distribution;
  REQUIRE(reader.readData(reader.files()[0], distribution, error));
  CHECK_EQ(util::toString(distribution.bytes), "<installer-gui-script/>");
  // The components come first in the heap, in their order.
  CHECK(reader.find("a.pkg/PackageInfo")->offset <
        reader.find("b.pkg/PackageInfo")->offset);
  CHECK(reader.find("b.pkg/PackageInfo")->offset <
        reader.files()[0].offset);
}

TEST("two members of a product cannot have one name") {
  const NamedComponent a("a");
  archive::XarWriter writer;
  xml::Element toc = archive::makeXarElement("toc");
  std::string error;
  CHECK(!package::addProduct(writer, toc, "x",
                             {{"a.pkg", &a}, {"a.pkg", &a}},
                             package::ProductFiles(), error));
  CHECK_EQ(error, "two members of the product have the name \"a.pkg\"");
  CHECK(!package::addProduct(writer, toc, "x", {{"Resources", &a}},
                             package::ProductFiles(), error));
}

TEST("a resource that was replaced after it was found is an error") {
  const NamedComponent a("a");
  const std::string file = ut::tmpDir() + "/replaced";
  const std::string other = ut::tmpDir() + "/replacement";
  REQUIRE(ut::writeFile(file, "text"));
  REQUIRE(ut::writeFile(other, "other"));
  package::ProductFiles files;
  files.resources = {makeResource("welcome.txt", file)};
  std::string error;
  REQUIRE(platform::renameFileOver(other, file));
  archive::XarWriter writer;
  xml::Element toc = archive::makeXarElement("toc");
  CHECK(!package::addProduct(writer, toc, "x", {{"a.pkg", &a}}, files,
                             error));
  CHECK_CONTAINS(error, "changed while it was packed");
}

TEST("resources go into their folders and Scripts stays as it is") {
  const NamedComponent a("a");
  const std::string file = ut::tmpDir() + "/resource";
  REQUIRE(ut::writeFile(file, "text"));
  package::ProductFiles files;
  files.resources = {makeResource("de.lproj/a.txt", file),
                     makeResource("de.lproj/b.txt", file),
                     makeResource("en.lproj/a.txt", file),
                     makeResource("welcome.txt", file)};
  files.scripts = util::toBytes("packed");
  archive::XarWriter writer;
  xml::Element toc = archive::makeXarElement("toc");
  std::string error;
  REQUIRE(package::addProduct(writer, toc, "x", {{"a.pkg", &a}}, files,
                              error));
  xml::Element xar = archive::makeXarElement("xar");
  xar.children.push_back(toc);
  REQUIRE(writer.prepare(xar, "2026-01-02T03:04:05", error));
  compress::MemorySink sink;
  REQUIRE(writer.write(sink, error));
  const archive::MemorySource source(sink.bytes);
  archive::XarReader reader;
  REQUIRE(reader.open(source, error));

  for (const char *path :
       {"Resources/de.lproj/a.txt", "Resources/de.lproj/b.txt",
        "Resources/en.lproj/a.txt", "Resources/welcome.txt"}) {
    const archive::XarFile *resource = reader.find(path);
    REQUIRE(resource != nullptr);
    compress::MemorySink content;
    REQUIRE(reader.readData(*resource, content, error));
    CHECK_EQ(util::toString(content.bytes), std::string("text"));
  }

  compress::MemorySink scripts;
  REQUIRE(reader.find("Scripts") != nullptr);
  REQUIRE(reader.readData(*reader.find("Scripts"), scripts, error));
  CHECK_EQ(util::toString(scripts.bytes), std::string("packed"));
}
