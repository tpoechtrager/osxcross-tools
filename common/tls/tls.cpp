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

#include "common/tls/tls.h"

#ifdef OSXCROSS_TOOLS_TLS_OPENSSL
#include "common/tls/openssl/openssl.h"
#endif
#ifdef OSXCROSS_TOOLS_TLS_MBEDTLS
#include "common/tls/mbedtls/mbedtls.h"
#endif

// Why the program has no backend (tls.mk).
#ifndef OSXCROSS_TOOLS_TLS_REASON
#define OSXCROSS_TOOLS_TLS_REASON ""
#endif

namespace tls {

namespace {

class SocketTransport : public Transport {
public:
  explicit SocketTransport(platform::Connection &connection)
      : stream(http::makePlainStream(connection)) {}

protected:
  http::Result sendData(const char *data, size_t size,
                        http::Clock::time_point deadline,
                        std::string &error) override {
    return stream->write(data, size, deadline, error);
  }

  http::Result receiveData(char *buffer, size_t size, size_t &count,
                           http::Clock::time_point deadline,
                           std::string &error) override {
    return stream->read(buffer, size, count, deadline, error);
  }

private:
  std::unique_ptr<http::Stream> stream;
};

class TLSConnector : public http::Connector {
public:
  bool isAvailable(std::string &error) override {
    Trust trust;
    return getBackend(error) && findTrust(trust, error);
  }

  http::Result connect(platform::Connection &connection,
                       const std::string &host,
                       http::Clock::time_point deadline,
                       std::unique_ptr<http::Stream> &stream,
                       std::string &error) override {
    const Backend *const backend = getBackend(error);
    Trust trust;

    if (!backend || !findTrust(trust, error))
      return http::RESULT_FAILED;

    return backend->connect(
        std::unique_ptr<Transport>(new SocketTransport(connection)), host,
        trust, deadline, stream, error);
  }
};

} // unnamed namespace

const std::vector<const Backend *> &getBackends() {
  static const std::vector<const Backend *> Backends = {
#ifdef OSXCROSS_TOOLS_TLS_OPENSSL
      &openssl::getBackend(),
#endif
#ifdef OSXCROSS_TOOLS_TLS_MBEDTLS
      &mbedtls::getBackend(),
#endif
  };
  return Backends;
}

const Backend *getBackend(std::string &error) {
  if (getBackends().empty()) {
    const std::string reason = OSXCROSS_TOOLS_TLS_REASON;
    error = "this program was built without TLS" +
            (reason.empty() ? reason : " (" + reason + ")") +
            "; https needs a build with OpenSSL or Mbed TLS";
    return nullptr;
  }

  std::string name;

  if (!platform::getEnvironment("OSXCROSS_TOOLS_TLS", name) || name.empty())
    return getBackends().front();

  for (const Backend *backend : getBackends()) {
    if (name == backend->getName())
      return backend;
  }

  error = "OSXCROSS_TOOLS_TLS: the TLS backend '" + name +
          "' is not compiled in";
  return nullptr;
}

http::Connector &getConnector() {
  static TLSConnector connector;
  return connector;
}

} // namespace tls
