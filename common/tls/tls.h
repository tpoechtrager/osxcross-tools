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

#ifndef OSXCROSS_COMMON_TLS_TLS_H
#define OSXCROSS_COMMON_TLS_TLS_H

/*
 * TLS for the HTTP client, for the client side of a connection only.
 *
 * A backend implements the abstract class Backend with a library. The
 * backends that are compiled in are chosen by the Makefile (tls.mk);
 * common/tls/tls.cpp is the only place that knows them by name. A program can
 * be built without any: getConnector() then says why https does not work.
 *
 * At least TLS 1.2 is used. The chain of the certificate and the host name
 * are always checked, and there is no way to turn that off.
 */

#include <memory>
#include <string>
#include <vector>

#include "common/base/http/stream.h"

namespace tls {

/*
 * The connection below TLS. The backends do not use sockets themselves: the
 * platform code knows how to write to a closed connection without SIGPIPE,
 * and the test program of the build has a server in memory instead.
 */
class Transport {
public:
  Transport() : result(http::RESULT_OK), ended(false) {}
  virtual ~Transport() {}

  // Starts an operation of the backend with its end time.
  void start(http::Clock::time_point newDeadline);

  // Both wait until something was done or the end time is reached. On failure,
  // the backend ends its operation and calls explain().
  bool send(const char *data, size_t size);
  // 'count' is 0 at the end of the connection.
  bool receive(char *buffer, size_t size, size_t &count);

  // Why an operation failed: the failure of the connection if there was one,
  // otherwise 'libraryError'.
  http::Result explain(const std::string &libraryError,
                       std::string &error) const;

protected:
  virtual http::Result sendData(const char *data, size_t size,
                                http::Clock::time_point deadline,
                                std::string &error) = 0;
  virtual http::Result receiveData(char *buffer, size_t size, size_t &count,
                                   http::Clock::time_point deadline,
                                   std::string &error) = 0;

private:
  http::Clock::time_point deadline;
  http::Result result; // of the first call that failed
  std::string failure;
  bool ended;
};

// What the certificate of a server is checked with.
struct Trust {
  Trust() : bySystem(false) {}

  // The root certificates in PEM. Text between them is ignored, and so are
  // certificates that the library cannot read, if there is one that it can.
  std::string roots;
  // The system checks the chain (platform::checkServerChain()), not 'roots'.
  bool bySystem;
};

class Backend {
public:
  virtual ~Backend() {}

  // "openssl" or "mbedtls".
  virtual const char *getName() const = 0;

  // The library that the program runs with, such as "OpenSSL 3.0.0 7 sep 2021"
  // or "Mbed TLS 4.1.2".
  virtual std::string getLibraryVersion() const = 0;

  // Starts TLS and checks the certificate. The stream owns the transport.
  // Backends and their streams are used by one thread at a time.
  virtual http::Result connect(std::unique_ptr<Transport> transport,
                               const std::string &host, const Trust &trust,
                               http::Clock::time_point deadline,
                               std::unique_ptr<http::Stream> &stream,
                               std::string &error) const = 0;
};

// The backends that are compiled in, the default one first; may be empty.
const std::vector<const Backend *> &getBackends();

// The backend that OSXCROSS_TOOLS_TLS names, else the default one. Null, with
// the reason in 'error', if there is none or the name is not one of them.
const Backend *getBackend(std::string &error);

// Finds the root certificates (trust.cpp): the file in SSL_CERT_FILE, else
// those of the system. An error if there are none.
bool findTrust(Trust &trust, std::string &error);

// Makes TLS connections with getBackend() and findTrust().
http::Connector &getConnector();

} // namespace tls

#endif // OSXCROSS_COMMON_TLS_TLS_H
