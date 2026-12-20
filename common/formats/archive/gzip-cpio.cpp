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

#include "common/formats/archive/gzip-cpio.h"

#include "common/formats/archive/stream-cpio.h"

namespace archive {

bool readGzipCpio(const Source &gzip, CpioHandler &handler,
                  std::string &error) {
  return readCpioStream(CPIO_GZIP, gzip, handler, error);
}

} // namespace archive
