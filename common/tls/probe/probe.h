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

#ifndef OSXCROSS_COMMON_TLS_PROBE_PROBE_H
#define OSXCROSS_COMMON_TLS_PROBE_PROBE_H

// The test program of the build (tls-probe.sh) for a TLS library, not part of
// the tools. probe.cpp has the test, <backend>/probe.cpp what it needs of the
// library: a server in the memory of the same program.

#include <memory>
#include <string>

#include "common/tls/tls.h"

namespace tls {
namespace probe {

class Server {
public:
  virtual ~Server() {}

  // Handles 'input' as far as it goes: the handshake, then data, which is
  // appended to 'received'.
  virtual void run() = 0;
  virtual void write(const std::string &data) = 0;
  // Sends the end of the data.
  virtual void close() = 0;

  std::string input;  // from the client
  std::string output; // to the client
  std::string received;
};

// A server with the certificate of certificates.h; null if the library has only
// the client side.
std::unique_ptr<Server> makeServer();

const Backend &getBackend();
bool checkLibraryVersion(std::string &error);

} // namespace probe
} // namespace tls

#endif // OSXCROSS_COMMON_TLS_PROBE_PROBE_H
