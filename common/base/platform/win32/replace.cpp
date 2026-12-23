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

  bool ok = writer.write(data.data(), data.size());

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
