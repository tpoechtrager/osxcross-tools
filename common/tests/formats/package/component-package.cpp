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

#include "common/formats/package/component-package.h"

#include <sys/stat.h>

#include "common/formats/archive/source.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/sink.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

package::Tree collect(const std::string &root) {
  package::Tree tree;
  std::string refusal, error;
  REQUIRE(package::collectTree(root, package::TreeRules(), tree, refusal,
                               error));
  return tree;
}

// The package of 'settings' in memory.
std::vector<uint8_t> build(const package::ComponentSettings &settings,
                           package::PackageInfo &info) {
  const std::string staging = ut::tmpDir() + "/component-staging";
  REQUIRE(ut::makeDirs(staging));
  platform::SignalBlock block;
  package::ComponentPackage component;
  std::string error;
  REQUIRE(component.prepare(settings, staging, block, error));
  info = component.getInfo();
  archive::XarWriter writer;
  xml::Element toc = archive::makeXarElement("toc");
  uint64_t id = 1;
  component.addTo(writer, toc, id);
  xml::Element root = archive::makeXarElement("xar");
  root.children.push_back(toc);
  REQUIRE(writer.prepare(root, "2026-01-02T03:04:05", error));
  compress::MemorySink sink;
  REQUIRE(writer.write(sink, error));
  return sink.bytes;
}

} // unnamed namespace

TEST("a component package has the members of pkgbuild in its order") {
  const std::string root = ut::tmpDir() + "/component-root";
  const std::string scripts = ut::tmpDir() + "/component-scripts";
  ut::removeAll(root);
  ut::removeAll(scripts);
  REQUIRE(ut::makeDirs(root));
  REQUIRE(ut::writeFile(root + "/a", "hello\n"));
  REQUIRE(ut::makeDirs(scripts));
  REQUIRE(ut::writeFile(scripts + "/postinstall", "#!/bin/sh\n"));

  const package::Tree payload = collect(root);
  const package::Tree scriptTree = collect(scripts);
  package::ComponentSettings settings;
  settings.info.identifier = "org.example.t";
  settings.info.version = "1";
  settings.payload = &payload;
  settings.scripts = &scriptTree;
  package::PackageInfo info;
  const std::vector<uint8_t> file = build(settings, info);
  CHECK_EQ(info.numberOfFiles, 2u);
  REQUIRE(info.postinstall.size() == 1);
  CHECK(info.preinstall.empty());

  std::string error;
  const archive::MemorySource source(file.data(), file.size());
  archive::XarReader reader;
  REQUIRE(reader.open(source, error));
  const std::vector<archive::XarFile> &files = reader.files();
  REQUIRE(files.size() == 4);
  const char *const names[] = {"PackageInfo", "Scripts", "Payload", "Bom"};

  for (size_t i = 0; i < 4; ++i) {
    CHECK_EQ(files[i].path, names[i]);
    compress::MemorySink content;
    REQUIRE(reader.readData(files[i], content, error));
  }

  CHECK(files[3].offset < files[2].offset);
  CHECK(files[2].offset < files[1].offset);
  CHECK(files[1].offset < files[0].offset);

  // Without payload there is no Bom.
  settings.payload = nullptr;
  settings.scripts = nullptr;
  const std::vector<uint8_t> empty = build(settings, info);
  CHECK(!info.hasPayload);
  const archive::MemorySource emptySource(empty.data(), empty.size());
  archive::XarReader emptyReader;
  REQUIRE(emptyReader.open(emptySource, error));
  REQUIRE(emptyReader.files().size() == 1);
  CHECK_EQ(emptyReader.files()[0].path, "PackageInfo");
}
