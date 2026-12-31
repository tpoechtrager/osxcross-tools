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

// Files for reading at an offset and for writing in one go (POSIX).

// Offsets above 4 GiB on 32-bit systems.
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif

#include "common/base/platform/platform.h"
#include "common/base/platform/posix/native.h"

#include <cerrno>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace platform {

FileReader::FileReader() : handle(-1), size(0) {}

FileReader::~FileReader() { close(); }

bool FileReader::open(const std::string &path) {
  close();
  int fd;

  do
    fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  while (fd < 0 && errno == EINTR);

  if (fd < 0)
    return false;

  struct stat st;

  if (fstat(fd, &st)) {
    const int error = errno;
    ::close(fd);
    errno = error;
    return false;
  }

  handle = fd;
  size = static_cast<uint64_t>(st.st_size);
  return true;
}

void FileReader::close() {
  if (handle != -1)
    ::close(static_cast<int>(handle));

  handle = -1;
  size = 0;
}

bool FileReader::getIdentity(uint64_t &device, uint64_t &file) const {
  struct stat st;

  if (handle == -1) {
    errno = EBADF;
    return false;
  }

  if (fstat(static_cast<int>(handle), &st) != 0)
    return false;

  device = static_cast<uint64_t>(st.st_dev);
  file = static_cast<uint64_t>(st.st_ino);
  return true;
}

bool FileReader::getInfo(FileInfo &info) const {
  struct stat st;

  if (handle == -1) {
    errno = EBADF;
    return false;
  }

  if (fstat(static_cast<int>(handle), &st) != 0)
    return false;

  posix::describeFile(st, info);
  return true;
}

bool FileReader::read(uint64_t offset, void *buffer, size_t length,
                      size_t &count) const {
  count = 0;

  if (handle == -1) {
    errno = EBADF;
    return false;
  }

  if (offset > static_cast<uint64_t>(INT64_MAX)) {
    errno = EOVERFLOW;
    return false;
  }

  uint8_t *out = static_cast<uint8_t *>(buffer);

  while (count < length) {
    const off_t position = static_cast<off_t>(offset + count);
    const ssize_t got = pread(static_cast<int>(handle), out + count,
                              length - count, position);

    if (got < 0) {
      if (errno == EINTR)
        continue;

      return false;
    }

    if (got == 0)
      break;

    count += static_cast<size_t>(got);
  }

  return true;
}

FileWriter::FileWriter() : handle(-1), written(0) {}

FileWriter::~FileWriter() { close(); }

namespace {

// Opens 'path' for writing with the given flags in addition.
bool openForWriting(FileWriter &writer, const std::string &path, int flags,
                    unsigned mode) {
  int fd;

  do
    fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC | flags,
                static_cast<mode_t>(mode));
  while (fd < 0 && errno == EINTR);

  if (fd < 0)
    return false;

  writer.handle = fd;
  writer.written = 0;
  return true;
}

} // unnamed namespace

bool FileWriter::open(const std::string &path, unsigned mode) {
  close();
  return openForWriting(*this, path, O_TRUNC, mode);
}

bool FileWriter::create(const std::string &path, unsigned mode) {
  close();
  return openForWriting(*this, path, O_EXCL, mode);
}

bool FileWriter::write(const void *data, size_t length) {
  if (handle == -1) {
    errno = EBADF;
    return false;
  }

  const uint8_t *in = static_cast<const uint8_t *>(data);
  size_t done = 0;

  while (done < length) {
    const ssize_t put = ::write(static_cast<int>(handle), in + done,
                                length - done);

    if (put < 0) {
      if (errno == EINTR)
        continue;

      return false;
    }

    done += static_cast<size_t>(put);
    written += static_cast<uint64_t>(put);
  }

  return true;
}

bool FileWriter::sync() {
  if (handle == -1) {
    errno = EBADF;
    return false;
  }

  while (fsync(static_cast<int>(handle)) != 0) {
    if (errno != EINTR)
      return false;
  }

  return true;
}

bool FileWriter::close() {
  if (handle == -1)
    return true;

  // The descriptor is gone after close(), also after EINTR, so it is not
  // closed twice.
  const int result = ::close(static_cast<int>(handle));
  const int error = errno;
  handle = -1;

  if (result && error != EINTR) {
    errno = error;
    return false;
  }

  return true;
}

} // namespace platform
