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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#include "handler/cpio.h"
#include "handler/handler.h"

namespace handler {

std::unique_ptr<Handler> createXarHandler(bool package);
std::unique_ptr<Handler> createPbzxHandler();
std::unique_ptr<Handler> createAeaHandler();
std::unique_ptr<Handler> createAarHandler();
std::unique_ptr<Handler> createCompressedHandler(detect::Format format);
std::unique_ptr<Handler> createMacBinaryHandler();
std::unique_ptr<Handler> createUdifHandler();
std::unique_ptr<Handler> createDiskHandler();
std::unique_ptr<Handler> createXipHandler();
std::unique_ptr<Handler> createApfsHandler();

std::unique_ptr<Handler> createHandler(detect::Format format) {
  switch (format) {
  case detect::XAR:
    return createXarHandler(false);
  case detect::PKG:
    return createXarHandler(true);
  case detect::XIP:
    return createXipHandler();
  case detect::PBZX:
    return createPbzxHandler();
  case detect::AEA:
    return createAeaHandler();
  case detect::AAR:
    return createAarHandler();
  case detect::CPIO:
    return createCpioHandler(PLAIN);
  case detect::GZIP_CPIO:
    return createCpioHandler(GZIP);
  case detect::XZ_CPIO:
    return createCpioHandler(XZ);
  case detect::BZIP2_CPIO:
    return createCpioHandler(BZIP2);
  case detect::GZIP:
  case detect::XZ:
  case detect::BZIP2:
    return createCompressedHandler(format);
  case detect::MACBINARY:
    return createMacBinaryHandler();
  case detect::UDIF:
    return createUdifHandler();
  case detect::DISK:
    return createDiskHandler();
  case detect::APFS:
    return createApfsHandler();
  default:
    break;
  }

  // Not reached: the program does not create a handler for an unknown format.
  return createCompressedHandler(detect::GZIP);
}

} // namespace handler
