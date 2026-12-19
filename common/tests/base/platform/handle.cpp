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

// FileReader and FileWriter (base/platform/platform.h).

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "common/base/platform/platform.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// The byte at 'position' of the test pattern.
uint8_t patternByte(uint64_t position) {
  return static_cast<uint8_t>((position * 7 + (position >> 8)) & 0xff);
}

std::string makePattern(size_t size) {
  std::string data(size, '\0');

  for (size_t i = 0; i < size; ++i)
    data[i] = static_cast<char>(patternByte(i));

  return data;
}

} // unnamed namespace

TEST("FileReader reads at any offset and returns the size") {
  const std::string path = ut::tmpDir() + "/pattern";
  const std::string data = makePattern(100000);
  REQUIRE(ut::writeFile(path, data));
  platform::FileReader reader;
  CHECK(!reader.isOpen());
  REQUIRE(reader.open(path));
  CHECK(reader.isOpen());
  CHECK_EQ(reader.getSize(), 100000u);
  char buffer[4096];
  size_t count = 99;
  REQUIRE(reader.read(70000, buffer, 4096, count));
  CHECK_EQ(count, 4096u);
  CHECK_EQ(std::string(buffer, count), data.substr(70000, 4096));
  // Backwards, to show that no read depends on an earlier one.
  REQUIRE(reader.read(3, buffer, 10, count));
  CHECK_EQ(std::string(buffer, count), data.substr(3, 10));
  REQUIRE(reader.read(0, buffer, 0, count));
  CHECK_EQ(count, 0u);
}

TEST("FileReader returns a short count at the end of the file") {
  const std::string path = ut::tmpDir() + "/short";
  REQUIRE(ut::writeFile(path, "0123456789"));
  platform::FileReader reader;
  REQUIRE(reader.open(path));
  char buffer[64];
  size_t count = 0;
  REQUIRE(reader.read(6, buffer, sizeof buffer, count));
  CHECK_EQ(std::string(buffer, count), "6789");
  REQUIRE(reader.read(10, buffer, sizeof buffer, count));
  CHECK_EQ(count, 0u);
  REQUIRE(reader.read(1000000, buffer, sizeof buffer, count));
  CHECK_EQ(count, 0u);
  CHECK(!reader.read(UINT64_MAX, buffer, 1, count));
  CHECK_EQ(count, 0u);
}

TEST("FileReader fails for a missing file and after close") {
  platform::FileReader reader;
  errno = 0;
  CHECK(!reader.open(ut::tmpDir() + "/missing"));
  CHECK_EQ(errno, ENOENT);
  CHECK(!reader.isOpen());
  REQUIRE(ut::writeFile(ut::tmpDir() + "/f", "abc"));
  REQUIRE(reader.open(ut::tmpDir() + "/f"));
  reader.close();
  CHECK(!reader.isOpen());
  CHECK_EQ(reader.getSize(), 0u);
  char buffer[1];
  size_t count = 1;
  CHECK(!reader.read(0, buffer, 1, count));
  CHECK_EQ(count, 0u);
  // open() replaces an open file.
  REQUIRE(reader.open(ut::tmpDir() + "/f"));
  REQUIRE(reader.open(ut::tmpDir() + "/f"));
  CHECK_EQ(reader.getSize(), 3u);
}

TEST("FileReader reads at offsets above 4 GiB") {
  const std::string path = ut::tmpDir() + "/sparse";
  const uint64_t offset = (uint64_t(5) << 30) + 12345;
  const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT, 0644);
  REQUIRE(fd >= 0);
  const char mark[] = "far away";
  const bool written =
      ftruncate(fd, static_cast<off_t>(offset + 100)) == 0 &&
      pwrite(fd, mark, sizeof mark, static_cast<off_t>(offset)) ==
          static_cast<ssize_t>(sizeof mark);
  ::close(fd);

  if (!written)
    SKIP("the file system has no large sparse files");

  platform::FileReader reader;
  REQUIRE(reader.open(path));
  CHECK_EQ(reader.getSize(), offset + 100);
  char buffer[sizeof mark];
  size_t count = 0;
  REQUIRE(reader.read(offset, buffer, sizeof buffer, count));
  CHECK_EQ(count, sizeof buffer);
  CHECK_EQ(std::string(buffer), "far away");
  // A read that crosses the end of the file.
  std::vector<char> tail(1000);
  REQUIRE(reader.read(offset + 90, tail.data(), tail.size(), count));
  CHECK_EQ(count, 10u);
  // The same byte that 4 GiB lower holds, a hole.
  REQUIRE(reader.read(offset - (uint64_t(4) << 30), buffer, 1, count));
  CHECK_EQ(count, 1u);
  CHECK_EQ(buffer[0], '\0');
  // stat() of a 32-bit off_t fails with EOVERFLOW for this file.
  platform::FileInfo info;
  REQUIRE(platform::getFileInfo(path, false, info));
  CHECK_EQ(info.size, offset + 100);
}

TEST("FileReader serves reads of several threads from one object") {
  const std::string path = ut::tmpDir() + "/threads";
  const std::string data = makePattern(1 << 20);
  REQUIRE(ut::writeFile(path, data));
  platform::FileReader reader;
  REQUIRE(reader.open(path));

  struct Worker {
    const platform::FileReader *reader;
    const std::string *data;
    unsigned seed;
    bool ok;

    void run() {
      uint64_t state = seed;
      ok = true;

      for (int i = 0; i < 2000; ++i) {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        const size_t offset = (state >> 33) % data->size();
        const size_t length = (state >> 20) % 3000;
        std::vector<char> buffer(length);
        size_t count = 0;

        if (!reader->read(offset, buffer.data(), length, count) ||
            count != std::min(length, data->size() - offset) ||
            (count && std::memcmp(buffer.data(), data->data() + offset, count)))
          ok = false;
      }
    }
  };

  Worker workers[4];
  platform::Thread threads[4];

  for (unsigned i = 0; i < 4; ++i) {
    workers[i].reader = &reader;
    workers[i].data = &data;
    workers[i].seed = i + 1;
    workers[i].ok = false;
    Worker *worker = &workers[i];
    REQUIRE(threads[i].start([worker] { worker->run(); }));
  }

  for (unsigned i = 0; i < 4; ++i) {
    threads[i].join();
    CHECK(workers[i].ok);
  }
}

TEST("FileWriter writes a file and counts the bytes") {
  const std::string path = ut::tmpDir() + "/out";
  const std::string data = makePattern(200000);
  platform::FileWriter writer;
  CHECK(!writer.isOpen());
  REQUIRE(writer.open(path, 0600));
  REQUIRE(writer.write(data.data(), 70000));
  CHECK_EQ(writer.getWritten(), 70000u);
  REQUIRE(writer.write(data.data() + 70000, data.size() - 70000));
  REQUIRE(writer.write(nullptr, 0));
  CHECK_EQ(writer.getWritten(), data.size());
  CHECK(writer.close());
  CHECK(!writer.isOpen());
  CHECK(writer.close());
  std::string back;
  REQUIRE(ut::readFile(path, back));
  CHECK_EQ(back, data);
  struct stat st;
  REQUIRE(stat(path.c_str(), &st) == 0);
  CHECK_EQ(static_cast<unsigned>(st.st_mode & 0777), 0600u);
}

TEST("FileWriter truncates an existing file and fails without a directory") {
  const std::string path = ut::tmpDir() + "/old";
  REQUIRE(ut::writeFile(path, "a long old content"));
  platform::FileWriter writer;
  REQUIRE(writer.open(path));
  REQUIRE(writer.write("new", 3));
  REQUIRE(writer.close());
  std::string back;
  REQUIRE(ut::readFile(path, back));
  CHECK_EQ(back, "new");
  errno = 0;
  CHECK(!writer.open(ut::tmpDir() + "/no/such/dir/file"));
  CHECK_EQ(errno, ENOENT);
  CHECK(!writer.write("x", 1));
}

TEST("FileWriter reports a write error") {
  platform::FileWriter writer;

  if (!writer.open("/dev/full"))
    SKIP("no /dev/full");

  CHECK(!writer.write("x", 1));
  CHECK_EQ(errno, ENOSPC);
}

TEST("FileWriter::create makes a new file and does not touch an existing one") {
  const std::string path = ut::tmpDir() + "/created";
  platform::FileWriter writer;
  REQUIRE(writer.create(path, 0600));
  REQUIRE(writer.write("first", 5));
  REQUIRE(writer.close());
  struct stat st;
  REQUIRE(stat(path.c_str(), &st) == 0);
  CHECK_EQ(static_cast<unsigned>(st.st_mode & 0777), 0600u);

  errno = 0;
  CHECK(!writer.create(path));
  CHECK_EQ(errno, EEXIST);
  CHECK(!writer.isOpen());
  std::string back;
  REQUIRE(ut::readFile(path, back));
  CHECK_EQ(back, "first");
}

TEST("FileWriter::create does not follow a symbolic link") {
  const std::string target = ut::tmpDir() + "/link-target";
  const std::string link = ut::tmpDir() + "/link";
  REQUIRE(ut::writeFile(target, "keep"));
  REQUIRE(platform::makeSymlink(target, link));
  platform::FileWriter writer;
  errno = 0;
  CHECK(!writer.create(link));
  CHECK_EQ(errno, EEXIST);
  std::string back;
  REQUIRE(ut::readFile(target, back));
  CHECK_EQ(back, "keep");

  // A dangling link is taken as well, and its target is not created.
  const std::string missing = ut::tmpDir() + "/missing-target";
  const std::string dangling = ut::tmpDir() + "/dangling";
  REQUIRE(platform::makeSymlink(missing, dangling));
  errno = 0;
  CHECK(!writer.create(dangling));
  CHECK_EQ(errno, EEXIST);
  struct stat st;
  CHECK(stat(missing.c_str(), &st) != 0);
}
