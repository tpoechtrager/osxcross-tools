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

// The part of the test program (../probe/probe.h) for OpenSSL and LibreSSL.

#include <openssl/bio.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>

#include "common/tls/openssl/openssl.h"
#include "common/tls/probe/certificates.h"
#include "common/tls/probe/probe.h"

namespace tls {
namespace probe {

namespace {

class OpenSSLServer : public Server {
public:
  OpenSSLServer()
      : context(SSL_CTX_new(TLS_server_method())), ssl(nullptr),
        in(BIO_new(BIO_s_mem())), out(BIO_new(BIO_s_mem())) {
    BIO *const certificateText = BIO_new_mem_buf(Certificate, -1);
    BIO *const keyText = BIO_new_mem_buf(Key, -1);
    X509 *const certificate =
        PEM_read_bio_X509(certificateText, nullptr, nullptr, nullptr);
    EVP_PKEY *const key =
        PEM_read_bio_PrivateKey(keyText, nullptr, nullptr, nullptr);

    // A failure shows in the handshake.
    if (context && certificate && key) {
      SSL_CTX_use_certificate(context, certificate);
      SSL_CTX_use_PrivateKey(context, key);
      ssl = SSL_new(context);
    }

    X509_free(certificate);
    EVP_PKEY_free(key);
    BIO_free(certificateText);
    BIO_free(keyText);

    if (ssl) {
      // Without data, more may follow.
      BIO_set_mem_eof_return(in, -1);
      SSL_set_bio(ssl, in, out);
      SSL_set_accept_state(ssl);
    }
  }

  ~OpenSSLServer() override {
    if (ssl) {
      SSL_free(ssl);
    } else {
      BIO_free(in);
      BIO_free(out);
    }

    SSL_CTX_free(context);
  }

  OpenSSLServer(const OpenSSLServer &) = delete;
  OpenSSLServer &operator=(const OpenSSLServer &) = delete;

  void run() override {
    if (!ssl)
      return;

    if (!input.empty())
      BIO_write(in, input.data(), static_cast<int>(input.size()));

    input.clear();
    char buffer[4096];

    int count;

    // Does the handshake, too. LibreSSL stops after each message of it.
    do {
      const int left = BIO_pending(in);
      count = SSL_read(ssl, buffer, sizeof(buffer));

      if (count > 0)
        received.append(buffer, static_cast<size_t>(count));
      else if (BIO_pending(in) == left)
        break;
    } while (count > 0 || BIO_pending(in) > 0);

    takeOutput();
  }

  void write(const std::string &data) override {
    SSL_write(ssl, data.data(), static_cast<int>(data.size()));
    takeOutput();
  }

  void close() override {
    SSL_shutdown(ssl);
    takeOutput();
  }

private:
  void takeOutput() {
    char buffer[4096];

    for (int count; (count = BIO_read(out, buffer, sizeof(buffer))) > 0;)
      output.append(buffer, static_cast<size_t>(count));
  }

  SSL_CTX *const context;
  SSL *ssl;
  BIO *const in;
  BIO *const out;
};

} // unnamed namespace

std::unique_ptr<Server> makeServer() {
  return std::unique_ptr<Server>(new OpenSSLServer);
}

const Backend &getBackend() { return openssl::getBackend(); }

bool checkLibraryVersion(std::string &error) {
  return openssl::checkLibraryVersion(error);
}

} // namespace probe
} // namespace tls
