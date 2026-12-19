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

#include "common/base/platform/platform.h"
#include "common/base/platform/win32/native.h"

namespace platform {

uint64_t getAvailableMemory() {
  MEMORYSTATUSEX status;
  status.dwLength = sizeof(status);

  // ullAvailPhys is the physical memory that can be used at once: it includes
  // the standby list, which holds cached pages.
  if (!GlobalMemoryStatusEx(&status))
    return 0;

  return status.ullAvailPhys;
}

uint64_t getProcessMemoryLimit() {
  return sizeof(void *) == 4 ? static_cast<uint64_t>(2) << 30 : 0;
}

} // namespace platform
