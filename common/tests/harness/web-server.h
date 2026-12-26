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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_WEB_SERVER_H
#define OSXCROSS_COMMON_TESTS_HARNESS_WEB_SERVER_H

// A local HTTP server with and without TLS, and certificates for it, made by
// tests/scripts/web.py. The tests that use them are skipped without python3,
// and those that need certificates without openssl.

#include <string>
#include <vector>

namespace harness {

// Writes the PKI of web.py into ut::tmpDir()/<name> and returns the
// directory: ca.pem and other-ca.pem, two roots, and good.pem, wrong.pem and
// expired.pem, the certificates of servers with their keys.
std::string makeWebPKI(const std::string &name = "web-pki");

// The TLS versions from 1.2 on that the server supports: "1.2" and, unless
// Python has an old LibreSSL as on macOS, "1.3".
std::vector<std::string> getTLSVersions();

// "web.py serve" on 127.0.0.1 with a free port, while the object lives. See
// web.py for the modes.
class WebServer {
public:
  // With TLS if there is a certificate; 'version' is the only TLS version that
  // the server accepts ("1.1", "1.2", "1.3"), or empty.
  explicit WebServer(const std::string &mode,
                     const std::string &certificate = std::string(),
                     const std::string &version = std::string());
  ~WebServer();
  WebServer(const WebServer &) = delete;
  WebServer &operator=(const WebServer &) = delete;

  const std::string &getPort() const { return port; }

  // "http://localhost:<port><path>", or https with a certificate.
  std::string getURL(const std::string &path = "/") const;

  // The head of a request, from 1 on, with LF at the ends of the lines; empty
  // if there was none.
  std::string getRequest(int number = 1) const;

  // "<size> <SHA-256>" of its body.
  std::string getBody(int number = 1) const;

private:
  std::string dir;
  std::string port;
  bool secure;
  int pid;
};

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_WEB_SERVER_H
