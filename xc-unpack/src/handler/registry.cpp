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

#include "handler/handler.h"

namespace handler {

std::unique_ptr<Handler> createXarHandler();
std::unique_ptr<Handler> createPbzxHandler();
std::unique_ptr<Handler> createAeaHandler();
std::unique_ptr<Handler> createAarHandler();
std::unique_ptr<Handler> createCpioHandler(bool gzip);
std::unique_ptr<Handler> createGzipHandler();
std::unique_ptr<Handler> createMacBinaryHandler();
std::unique_ptr<Handler> createUdifHandler();
std::unique_ptr<Handler> createXipHandler();

namespace {

// Streams that are recognized but have no reader behind the commands yet.
class StreamHandler : public Handler {
public:
  explicit StreamHandler(detect::Format format) : kind(format) {}

  detect::Format format() const override { return kind; }

protected:
  std::string hint(const char *) const override {
    return "standalone xz and bzip2 streams are not supported yet";
  }

private:
  detect::Format kind;
};

} // unnamed namespace

std::unique_ptr<Handler> createHandler(detect::Format format) {
  switch (format) {
  case detect::XAR:
    return createXarHandler();
  case detect::XIP:
    return createXipHandler();
  case detect::PBZX:
    return createPbzxHandler();
  case detect::AEA:
    return createAeaHandler();
  case detect::AAR:
    return createAarHandler();
  case detect::CPIO:
    return createCpioHandler(false);
  case detect::GZIP_CPIO:
    return createCpioHandler(true);
  case detect::GZIP:
    return createGzipHandler();
  case detect::MACBINARY:
    return createMacBinaryHandler();
  case detect::UDIF:
    return createUdifHandler();
  default:
    return std::unique_ptr<Handler>(new StreamHandler(format));
  }
}

} // namespace handler
