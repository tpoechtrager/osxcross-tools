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

// Files for reading at an offset and for writing in one go (Windows).

#include "common/base/platform/platform.h"
#include "common/base/platform/win32/native.h"

#include <cerrno>

namespace platform {

namespace {

// ReadFile() and WriteFile() take a DWORD; a request of 1 GiB is well below
// the limit and large enough not to matter for speed.
const size_t MaxRequest = 0x40000000;

HANDLE toHandle(intptr_t handle) {
  return reinterpret_cast<HANDLE>(handle);
}

intptr_t fromHandle(HANDLE handle) {
  return reinterpret_cast<intptr_t>(handle);
}

const DWORD ShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

} // unnamed namespace

FileReader::FileReader() : handle(-1), size(0) {}

FileReader::~FileReader() { close(); }

bool FileReader::open(const std::string &path) {
  close();

  // An overlapped handle has no file position and is not serialized by the
  // system, so that threads can read from it at the same time.
  const HANDLE file = CreateFileW(
      win32::toLinkedPath(path, /*followLast=*/true).c_str(), GENERIC_READ,
      ShareAll, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);

  if (file == INVALID_HANDLE_VALUE) {
    win32::setErrnoFromLastError();
    return false;
  }

  LARGE_INTEGER length;

  if (!GetFileSizeEx(file, &length)) {
    const DWORD error = GetLastError();
    CloseHandle(file);
    return win32::fail(error);
  }

  handle = fromHandle(file);
  size = static_cast<uint64_t>(length.QuadPart);
  return true;
}

void FileReader::close() {
  if (handle != -1)
    CloseHandle(toHandle(handle));

  handle = -1;
  size = 0;
}

bool FileReader::getIdentity(uint64_t &device, uint64_t &file) const {
  BY_HANDLE_FILE_INFORMATION data;

  if (handle == -1) {
    errno = EBADF;
    return false;
  }

  if (!GetFileInformationByHandle(toHandle(handle), &data))
    return win32::fail(GetLastError());

  device = data.dwVolumeSerialNumber;
  file = (static_cast<uint64_t>(data.nFileIndexHigh) << 32) |
         data.nFileIndexLow;
  return true;
}

bool FileReader::getInfo(FileInfo &info) const {
  BY_HANDLE_FILE_INFORMATION data;

  if (handle == -1) {
    errno = EBADF;
    return false;
  }

  if (!GetFileInformationByHandle(toHandle(handle), &data))
    return win32::fail(GetLastError());

  // The name is not known here, so no file is executable.
  win32::describeFile(data, 0, std::string(), info);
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

  // Each call waits on its own event.
  const HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);

  if (!event)
    return win32::fail(GetLastError());

  uint8_t *out = static_cast<uint8_t *>(buffer);
  bool ok = true;

  while (count < length) {
    const uint64_t position = offset + count;
    const size_t request =
        length - count > MaxRequest ? MaxRequest : length - count;
    OVERLAPPED overlapped = OVERLAPPED();
    overlapped.Offset = static_cast<DWORD>(position & 0xffffffffu);
    overlapped.OffsetHigh = static_cast<DWORD>(position >> 32);
    overlapped.hEvent = event;
    ResetEvent(event);
    DWORD got = 0;
    DWORD error = ERROR_SUCCESS;

    if (!ReadFile(toHandle(handle), out + count,
                  static_cast<DWORD>(request), nullptr, &overlapped)) {
      error = GetLastError();

      if (error == ERROR_IO_PENDING) {
        error = GetOverlappedResult(toHandle(handle), &overlapped, &got, TRUE)
                    ? ERROR_SUCCESS
                    : GetLastError();
      }
    } else if (!GetOverlappedResult(toHandle(handle), &overlapped, &got,
                                    TRUE)) {
      error = GetLastError();
    }

    if (error == ERROR_HANDLE_EOF)
      break;

    if (error != ERROR_SUCCESS) {
      win32::fail(error);
      ok = false;
      break;
    }

    if (got == 0)
      break;

    count += got;
  }

  CloseHandle(event);
  return ok;
}

FileWriter::FileWriter() : handle(-1), written(0) {}

FileWriter::~FileWriter() { close(); }

namespace {

bool openForWriting(FileWriter &writer, const std::string &path,
                    DWORD disposition) {
  // CREATE_NEW must fail on a link that has the name.
  const HANDLE file = CreateFileW(
      win32::toLinkedPath(path, disposition != CREATE_NEW).c_str(),
      GENERIC_WRITE, ShareAll, nullptr, disposition, FILE_ATTRIBUTE_NORMAL,
      nullptr);

  if (file == INVALID_HANDLE_VALUE) {
    win32::setErrnoFromLastError();
    return false;
  }

  writer.handle = fromHandle(file);
  writer.written = 0;
  return true;
}

} // unnamed namespace

bool FileWriter::open(const std::string &path, unsigned) {
  close();
  return openForWriting(*this, path, CREATE_ALWAYS);
}

bool FileWriter::create(const std::string &path, unsigned) {
  close();
  return openForWriting(*this, path, CREATE_NEW);
}

bool FileWriter::write(const void *data, size_t length) {
  if (handle == -1) {
    errno = EBADF;
    return false;
  }

  const uint8_t *in = static_cast<const uint8_t *>(data);
  size_t done = 0;

  while (done < length) {
    const size_t request =
        length - done > MaxRequest ? MaxRequest : length - done;
    DWORD put = 0;

    if (!WriteFile(toHandle(handle), in + done, static_cast<DWORD>(request),
                   &put, nullptr))
      return win32::fail(GetLastError());

    done += put;
    written += put;
  }

  return true;
}

bool FileWriter::sync() {
  if (handle == -1) {
    errno = EBADF;
    return false;
  }

  return FlushFileBuffers(toHandle(handle)) ? true
                                            : win32::fail(GetLastError());
}

bool FileWriter::close() {
  if (handle == -1)
    return true;

  const BOOL result = CloseHandle(toHandle(handle));
  const DWORD error = GetLastError();
  handle = -1;
  return result ? true : win32::fail(error);
}

} // namespace platform
