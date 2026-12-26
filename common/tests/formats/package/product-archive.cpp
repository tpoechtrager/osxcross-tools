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

#include "common/base/util/bytes.h"
#include "common/formats/archive/source.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/sink.h"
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

} // unnamed namespace

TEST("a product has its Distribution first and a folder for each component") {
  const NamedComponent a("a"), b("b");
  archive::XarWriter writer;
  xml::Element toc = archive::makeXarElement("toc");
  std::string error;
  REQUIRE(package::addProduct(writer, toc, "<installer-gui-script/>",
                              {{"a.pkg", &a}, {"b.pkg", &b}}, error));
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
                             {{"a.pkg", &a}, {"a.pkg", &a}}, error));
  CHECK_EQ(error, "two members of the product have the name \"a.pkg\"");
  CHECK(!package::addProduct(writer, toc, "x", {{"Resources", &a}}, error));
}
