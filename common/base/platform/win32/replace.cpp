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

// What the replacement of a file needs: a new file like the old one, and an
// end of the program that waits until the files are in place.

#include "common/base/platform/platform.h"
#include "common/base/platform/win32/native.h"

#include <cerrno>

namespace platform {

namespace {

// The console calls the handler in a thread of its own.
volatile LONG blocks = 0;
volatile LONG interrupted = 0;

BOOL WINAPI holdControl(DWORD type) {
  InterlockedExchange(&interrupted, 1);

  if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT)
    return TRUE;

  // The system ends the program as soon as the handler returns.
  while (InterlockedCompareExchange(&blocks, 0, 0))
    Sleep(10);

  return FALSE;
}

} // unnamed namespace

bool getAttribute(const std::string &, const std::string &,
                  std::vector<uint8_t> &) {
  errno = ENOTSUP;
  return false;
}

bool createReplacement(const std::string &original, const std::string &path,
                       const std::vector<uint8_t> &data,
                       const std::vector<Attribute> &attributes) {
  return createReplacement(
      original, path,
      [&data](FileWriter &writer) {
        return writer.write(data.data(), data.size());
      },
      attributes);
}

bool createReplacement(const std::string &original, const std::string &path,
                       const std::function<bool(FileWriter &)> &content,
                       const std::vector<Attribute> &attributes) {
  if (!attributes.empty()) {
    errno = ENOTSUP;
    return false;
  }

  FileInfo info;

  if (!original.empty() && !getFileInfo(original, /*followLinks=*/true, info))
    return false;

  FileWriter writer;

  if (!writer.create(path))
    return false;

  bool ok = content(writer);

  if (ok && !FlushFileBuffers(reinterpret_cast<HANDLE>(writer.handle)))
    ok = win32::fail(GetLastError());

  int saved = errno;

  if (!writer.close() && ok) {
    ok = false;
    saved = errno;
  }

  if (ok && !original.empty() && !setMode(path, info.mode)) {
    ok = false;
    saved = errno;
  }

  if (!ok)
    removeFile(path);

  errno = saved;
  return ok;
}

FileUpdater::FileUpdater() : handle(-1) {}

FileUpdater::~FileUpdater() { close(); }

bool FileUpdater::open(const std::string &path) {
  close();
  FileInfo info;

  if (!getFileInfo(path, /*followLinks=*/true, info))
    return false;

  if (info.type != FILE_REGULAR || info.linkCount != 1) {
    errno = ENOTSUP;
    return false;
  }

  return openExisting(path);
}

bool FileUpdater::openExisting(const std::string &path) {
  close();
  FileInfo info;

  if (!getFileInfo(path, /*followLinks=*/true, info))
    return false;

  if (info.type != FILE_REGULAR) {
    errno = ENOTSUP;
    return false;
  }

  const HANDLE file = CreateFileW(
      win32::toLinkedPath(path, /*followLast=*/true).c_str(),
      GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
      FILE_ATTRIBUTE_NORMAL, nullptr);

  if (file == INVALID_HANDLE_VALUE)
    return win32::fail(GetLastError());

  handle = reinterpret_cast<intptr_t>(file);
  return true;
}

void FileUpdater::close() { finish(); }

bool FileUpdater::finish() {
  if (handle == -1)
    return true;

  const HANDLE file = reinterpret_cast<HANDLE>(handle);
  handle = -1;

  if (!CloseHandle(file))
    return win32::fail(GetLastError());

  return true;
}

bool FileUpdater::read(uint64_t offset, void *buffer, size_t size,
                       size_t &count) {
  uint8_t *out = static_cast<uint8_t *>(buffer);
  count = 0;

  while (count < size) {
    const uint64_t position = offset + count;
    OVERLAPPED overlapped = {};
    overlapped.Offset = static_cast<DWORD>(position);
    overlapped.OffsetHigh = static_cast<DWORD>(position >> 32);
    const size_t room = size - count;
    const DWORD request =
        room > 0x40000000 ? 0x40000000 : static_cast<DWORD>(room);
    DWORD got = 0;

    if (!ReadFile(reinterpret_cast<HANDLE>(handle), out + count, request, &got,
                  &overlapped)) {
      if (GetLastError() == ERROR_HANDLE_EOF)
        break;

      return win32::fail(GetLastError());
    }

    if (!got)
      break;

    count += got;
  }

  return true;
}

bool FileUpdater::write(uint64_t offset, const void *data, size_t size) {
  const uint8_t *in = static_cast<const uint8_t *>(data);
  size_t done = 0;

  while (done < size) {
    const uint64_t position = offset + done;
    OVERLAPPED overlapped = {};
    overlapped.Offset = static_cast<DWORD>(position);
    overlapped.OffsetHigh = static_cast<DWORD>(position >> 32);
    const size_t room = size - done;
    const DWORD request =
        room > 0x40000000 ? 0x40000000 : static_cast<DWORD>(room);
    DWORD count = 0;

    if (!WriteFile(reinterpret_cast<HANDLE>(handle), in + done, request,
                   &count, &overlapped))
      return win32::fail(GetLastError());

    done += count;
  }

  return true;
}

bool FileUpdater::resize(uint64_t size) {
  LARGE_INTEGER position;
  position.QuadPart = static_cast<LONGLONG>(size);

  if (!SetFilePointerEx(reinterpret_cast<HANDLE>(handle), position, nullptr,
                        FILE_BEGIN) ||
      !SetEndOfFile(reinterpret_cast<HANDLE>(handle)))
    return win32::fail(GetLastError());

  return true;
}

bool FileUpdater::sync() {
  if (!FlushFileBuffers(reinterpret_cast<HANDLE>(handle)))
    return win32::fail(GetLastError());

  return true;
}

SignalBlock::SignalBlock() : impl(nullptr) {
  if (InterlockedIncrement(&blocks) == 1)
    SetConsoleCtrlHandler(holdControl, TRUE);
}

SignalBlock::~SignalBlock() {
  if (InterlockedDecrement(&blocks))
    return;

  SetConsoleCtrlHandler(holdControl, FALSE);

  if (InterlockedCompareExchange(&interrupted, 0, 0))
    ExitProcess(0xc000013a); // STATUS_CONTROL_C_EXIT
}

bool SignalBlock::isPending() const {
  return InterlockedCompareExchange(&interrupted, 0, 0) != 0;
}

} // namespace platform
