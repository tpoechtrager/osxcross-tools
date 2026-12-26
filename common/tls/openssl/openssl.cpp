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

#include "common/tls/openssl/openssl.h"

#include <climits>

#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509_vfy.h>
#include <openssl/x509v3.h>

// Only functions that OpenSSL 3.0.0 and LibreSSL 3.4.1 have, too.
#if !defined(LIBRESSL_VERSION_NUMBER) && \
    (!defined(OPENSSL_VERSION_MAJOR) || OPENSSL_VERSION_MAJOR < 3)
#error "the OpenSSL backend needs OpenSSL 3.0 or later, or LibreSSL"
#endif

#include "common/base/util/bytes.h"

namespace tls {
namespace openssl {

namespace {

struct Deleter {
  void operator()(SSL_CTX *context) const { SSL_CTX_free(context); }
  void operator()(SSL *ssl) const { SSL_free(ssl); }
  void operator()(BIO *bio) const { BIO_free(bio); }
  void operator()(X509 *certificate) const { X509_free(certificate); }
};

typedef std::unique_ptr<SSL_CTX, Deleter> Context;

// The text of the first error in OpenSSL's queue, which is emptied.
std::string takeError() {
  const unsigned long code = ERR_get_error();
  const char *const reason = code ? ERR_reason_error_string(code) : nullptr;
  ERR_clear_error();
  return reason ? std::string("TLS error: ") + reason
                : std::string("unknown TLS error");
}

/*
 * A BIO over the Transport. Its functions wait themselves, so OpenSSL never
 * has to try an operation again.
 */

Transport &getTransport(BIO *bio) {
  return *static_cast<Transport *>(BIO_get_data(bio));
}

int writeBIO(BIO *bio, const char *data, int size) {
  BIO_clear_retry_flags(bio);

  if (!data || size <= 0)
    return 0;

  return getTransport(bio).send(data, static_cast<size_t>(size)) ? size : -1;
}

int readBIO(BIO *bio, char *buffer, int size) {
  BIO_clear_retry_flags(bio);
  size_t count = 0;

  if (!buffer || size <= 0)
    return 0;

  if (!getTransport(bio).receive(buffer, static_cast<size_t>(size), count))
    return -1;

  return static_cast<int>(count);
}

long controlBIO(BIO *, int command, long, void *) {
  return command == BIO_CTRL_FLUSH ? 1 : 0;
}

int createBIO(BIO *bio) {
  BIO_set_init(bio, 1);
  return 1;
}

// Lives until the program ends.
const BIO_METHOD *getBIOMethod() {
  static const BIO_METHOD *const Method = [] {
    BIO_METHOD *const method =
        BIO_meth_new(BIO_get_new_index() | BIO_TYPE_SOURCE_SINK, "transport");

    if (!method || !BIO_meth_set_write(method, writeBIO) ||
        !BIO_meth_set_read(method, readBIO) ||
        !BIO_meth_set_ctrl(method, controlBIO) ||
        !BIO_meth_set_create(method, createBIO)) {
      BIO_meth_free(method);
      return static_cast<BIO_METHOD *>(nullptr);
    }

    return method;
  }();
  return Method;
}

// Adds the certificates of the PEM text; false if there is none.
bool addRoots(SSL_CTX *context, const std::string &roots) {
  X509_STORE *const store = SSL_CTX_get_cert_store(context);
  const std::unique_ptr<BIO, Deleter> bio(
      BIO_new_mem_buf(roots.data(), static_cast<int>(roots.size())));
  bool found = false;

  while (bio && BIO_pending(bio.get()) > 0) {
    const std::unique_ptr<X509, Deleter> certificate(
        PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr));

    if (certificate && X509_STORE_add_cert(store, certificate.get()))
      found = true;
  }

  ERR_clear_error();
  return found;
}

// The checks of the system instead of those of OpenSSL. 'argument' is the
// SystemCheck of the connection.
struct SystemCheck {
  std::string host;
  http::Clock::time_point deadline;
  std::string error;
};

int checkBySystem(X509_STORE_CTX *store, void *argument) {
  SystemCheck &check = *static_cast<SystemCheck *>(argument);
  std::vector<util::Bytes> chain;
  const auto add = [&chain](X509 *certificate) {
    const int size = i2d_X509(certificate, nullptr);

    if (size <= 0)
      return;

    chain.push_back(util::Bytes(static_cast<size_t>(size)));
    unsigned char *out = chain.back().data();
    i2d_X509(certificate, &out);
  };

  // The certificate of the server; the second list may have it, too.
  add(X509_STORE_CTX_get0_cert(store));
  STACK_OF(X509) *const others = X509_STORE_CTX_get0_untrusted(store);

  for (int i = 0; i < sk_X509_num(others); ++i)
    add(sk_X509_value(others, i));

  const bool valid = platform::checkServerChain(
      chain, check.host, http::getRemainingTime(check.deadline), check.error);
  X509_STORE_CTX_set_error(store, valid ? X509_V_OK
                                        : X509_V_ERR_CERT_UNTRUSTED);
  return valid ? 1 : 0;
}

class OpenSSLStream : public http::Stream {
public:
  explicit OpenSSLStream(std::unique_ptr<Transport> transport)
      : transport(std::move(transport)) {}

  http::Result connect(const std::string &host, const Trust &trust,
                       http::Clock::time_point deadline, std::string &error) {
    ERR_clear_error();
    transport->start(deadline);
    context.reset(SSL_CTX_new(TLS_client_method()));

    if (!context ||
        !SSL_CTX_set_min_proto_version(context.get(), TLS1_2_VERSION)) {
      error = takeError();
      return http::RESULT_FAILED;
    }

    SSL_CTX_set_verify(context.get(), SSL_VERIFY_PEER, nullptr);
    SSL_CTX_set_mode(context.get(), SSL_MODE_AUTO_RETRY);
    systemCheck.host = host;
    systemCheck.deadline = deadline;

    if (trust.bySystem) {
      SSL_CTX_set_cert_verify_callback(context.get(), checkBySystem,
                                       &systemCheck);
    } else if (!addRoots(context.get(), trust.roots)) {
      error = "cannot read the root certificates";
      return http::RESULT_FAILED;
    }

    ssl.reset(SSL_new(context.get()));
    BIO *const bio = getBIOMethod() ? BIO_new(getBIOMethod()) : nullptr;

    if (!ssl || !bio) {
      BIO_free(bio);
      error = takeError();
      return http::RESULT_FAILED;
    }

    BIO_set_data(bio, transport.get());
    SSL_set_bio(ssl.get(), bio, bio);
    X509_VERIFY_PARAM *const parameters = SSL_get0_param(ssl.get());
    X509_VERIFY_PARAM_set_hostflags(parameters,
                                    X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS);

    if (!X509_VERIFY_PARAM_set1_host(parameters, host.c_str(), host.size()) ||
        !SSL_set_tlsext_host_name(ssl.get(), host.c_str())) {
      error = takeError();
      return http::RESULT_FAILED;
    }

    if (SSL_connect(ssl.get()) == 1)
      return http::RESULT_OK;

    const long verified = SSL_get_verify_result(ssl.get());

    if (verified != X509_V_OK) {
      error = "the certificate of the server is not valid: " +
              (systemCheck.error.empty()
                   ? std::string(X509_verify_cert_error_string(verified))
                   : systemCheck.error);
      ERR_clear_error();
      return http::RESULT_UNTRUSTED;
    }

    return transport->explain(takeError(), error);
  }

  http::Result read(char *buffer, size_t size, size_t &count,
                    http::Clock::time_point deadline,
                    std::string &error) override {
    ERR_clear_error();
    transport->start(deadline);
    count = 0;

    if (size > INT_MAX)
      size = INT_MAX;

    for (;;) {
      const int result = SSL_read(ssl.get(), buffer, static_cast<int>(size));

      if (result > 0) {
        count = static_cast<size_t>(result);
        return http::RESULT_OK;
      }

      switch (SSL_get_error(ssl.get(), result)) {
      case SSL_ERROR_ZERO_RETURN:
        return http::RESULT_OK;
      // After a message that is not data, such as a session ticket.
      case SSL_ERROR_WANT_READ:
      case SSL_ERROR_WANT_WRITE:
        if (http::Clock::now() < deadline)
          continue;

        error.clear();
        return http::RESULT_TIMED_OUT;
      default:
        return transport->explain(takeError(), error);
      }
    }
  }

  http::Result write(const char *data, size_t size,
                     http::Clock::time_point deadline,
                     std::string &error) override {
    ERR_clear_error();
    transport->start(deadline);

    while (size) {
      const int part = size < INT_MAX ? static_cast<int>(size) : INT_MAX;
      const int result = SSL_write(ssl.get(), data, part);

      if (result <= 0)
        return transport->explain(takeError(), error);

      data += result;
      size -= static_cast<size_t>(result);
    }

    return http::RESULT_OK;
  }

  http::Result close(http::Clock::time_point deadline,
                     std::string &error) override {
    ERR_clear_error();
    transport->start(deadline);

    // Sends the end of the data and does not wait for the one of the server.
    if (SSL_shutdown(ssl.get()) < 0)
      return transport->explain(takeError(), error);

    return http::RESULT_OK;
  }

private:
  // In this order: the last ones use the first ones.
  const std::unique_ptr<Transport> transport;
  SystemCheck systemCheck;
  Context context;
  std::unique_ptr<SSL, Deleter> ssl;
};

class OpenSSLBackend : public Backend {
public:
  const char *getName() const override { return "openssl"; }

  std::string getLibraryVersion() const override {
    return OpenSSL_version(OPENSSL_VERSION);
  }

  http::Result connect(std::unique_ptr<Transport> transport,
                       const std::string &host, const Trust &trust,
                       http::Clock::time_point deadline,
                       std::unique_ptr<http::Stream> &stream,
                       std::string &error) const override {
    std::unique_ptr<OpenSSLStream> result(
        new OpenSSLStream(std::move(transport)));
    const http::Result status = result->connect(host, trust, deadline, error);

    if (status == http::RESULT_OK)
      stream = std::move(result);

    return status;
  }
};

} // unnamed namespace

const Backend &getBackend() {
  static const OpenSSLBackend Instance;
  return Instance;
}

bool checkLibraryVersion(std::string &error) {
  const std::string version = OpenSSL_version(OPENSSL_VERSION);
#ifdef LIBRESSL_VERSION_NUMBER
  // Every release may change the interface of the library.
  const bool same = version == LIBRESSL_VERSION_TEXT;
#else
  const bool same = version.compare(0, 8, "OpenSSL ") == 0 &&
                    OpenSSL_version_num() >> 28 == OPENSSL_VERSION_MAJOR;
#endif

  if (!same)
    error = "the headers are those of " OPENSSL_VERSION_TEXT
            ", but the library is " + version;

  return same;
}

} // namespace openssl
} // namespace tls
