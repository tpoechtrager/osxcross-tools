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
 *  exception for OpenSSL; see common/COPYING.                        *
 ***********************************************************************/

#include "common/tests/harness/image.h"

#include "common/base/platform/platform.h"
#include "common/formats/image/udif.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

namespace {

class Collect : public image::VolumeVisitor {
public:
  Action entry(const image::VolumeEntry &entry) override {
    entries[entry.path] = entry;
    return CONTINUE;
  }

  std::map<std::string, image::VolumeEntry> entries;
};

} // unnamed namespace

std::string readDisk(const std::string &path) {
  archive::FileSource file;
  std::string error, bytes;
  REQUIRE(file.open(path, error));
  image::UdifImage udif;

  if (!udif.open(file, error)) {
    REQUIRE(ut::readFile(path, bytes));
    return bytes;
  }

  bytes.resize(static_cast<size_t>(udif.size()));
  REQUIRE(udif.read(0, reinterpret_cast<uint8_t *>(&bytes[0]), bytes.size(),
                    error));
  return bytes;
}

Volume::Volume(const std::string &path) {
  std::string error;
  REQUIRE(source.open(path, error));
  REQUIRE(container.open(source, error) == image::apfs::OPENED);
  REQUIRE(container.volumes().size() == 1);
  info = container.volumes()[0];
  REQUIRE(volume.open(container, info, error) == image::apfs::OPENED);
  Collect found;
  REQUIRE(volume.walk(found, error));
  entries = found.entries;
}

std::string Volume::read(const std::string &name) {
  std::string content(static_cast<size_t>(entries[name].size), 0);
  std::string error;
  REQUIRE(volume.readFile(entries[name], 0,
                          reinterpret_cast<uint8_t *>(&content[0]),
                          content.size(), error));
  return content;
}

std::string listImage(const std::string &path) {
  // The volume is the whole disk or the partition of the first GPT entry.
  static const char *const Script = R"(
import runpy, struct, sys

def run(script, *args):
    sys.argv = [script] + list(args)
    runpy.run_path(sys.argv_dir + "/" + script, run_name="__main__")

sys.argv_dir, image, work = sys.argv[1:]
run("udif-check.py", image, work + "/disk.raw")
with open(work + "/disk.raw", "rb") as file:
    disk = file.read()
def is_apfs(volume):
    return volume[32:36] == b"NXSB"

if disk[1024:1026] != b"H+" and not is_apfs(disk):
    first, last = struct.unpack("<QQ", disk[1024 + 32:1024 + 48])
    disk = disk[first * 512:(last + 1) * 512]
with open(work + "/volume.raw", "wb") as file:
    file.write(disk)
run("apfs-check.py" if is_apfs(disk) else "hfs-check.py",
    work + "/volume.raw")
)";
  return runPython(Script, {UT_COMMON_DIR "/tests/scripts",
                            platform::getAbsolutePath(path), ut::tmpDir()})
      .out;
}

} // namespace harness
