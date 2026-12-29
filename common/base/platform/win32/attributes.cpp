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


#include "common/base/platform/attributes.h"

#include <cerrno>

namespace platform {

bool listAttributes(const std::string &, std::vector<std::string> &) {
  errno = ENOTSUP;
  return false;
}

bool readEntryAttribute(const std::string &, const std::string &,
                        std::vector<uint8_t> &, uint64_t) {
  errno = ENOTSUP;
  return false;
}

bool writeEntryAttribute(const std::string &, const std::string &,
                         const std::vector<uint8_t> &) {
  errno = ENOTSUP;
  return false;
}

bool listHandleAttributes(intptr_t, std::vector<std::string> &) {
  errno = ENOTSUP;
  return false;
}

bool readHandleAttribute(intptr_t, const std::string &, std::vector<uint8_t> &,
                         uint64_t) {
  errno = ENOTSUP;
  return false;
}

bool writeHandleAttribute(intptr_t, const std::string &,
                          const std::vector<uint8_t> &) {
  errno = ENOTSUP;
  return false;
}

} // namespace platform
