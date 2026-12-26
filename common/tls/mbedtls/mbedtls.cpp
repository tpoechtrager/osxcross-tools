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

#include "common/tls/mbedtls/mbedtls.h"

#include <climits>

#include <mbedtls/error.h>
#include <mbedtls/ssl.h>
#include <mbedtls/version.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

#if MBEDTLS_VERSION_NUMBER < 0x03060000
#error "the Mbed TLS backend needs Mbed TLS 3.6 or later"
#endif

#include "common/base/util/bytes.h"

namespace tls {
namespace mbedtls {

namespace {

std::string describe(int code) {
  char text[200];
  mbedtls_strerror(code, text, sizeof(text));
  return std::string("TLS error: ") + text;
}

#if MBEDTLS_VERSION_MAJOR < 4
// Mbed TLS 4 takes its random numbers from there by itself.
int getRandom(void *, unsigned char *out, size_t size) {
  return psa_generate_random(out, size) == PSA_SUCCESS
             ? 0
             : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}
#endif

// The functions of the Transport wait themselves, so Mbed TLS never has to try
// an operation again. The number of the error does not matter: explain() knows
// the reason.
int sendData(void *context, const unsigned char *data, size_t size) {
  if (size > INT_MAX)
    size = INT_MAX;

  return static_cast<Transport *>(context)->send(
             reinterpret_cast<const char *>(data), size)
             ? static_cast<int>(size)
             : MBEDTLS_ERR_SSL_CONN_EOF;
}

int receiveData(void *context, unsigned char *buffer, size_t size) {
  size_t count = 0;

  if (size > INT_MAX)
    size = INT_MAX;

  return static_cast<Transport *>(context)->receive(
             reinterpret_cast<char *>(buffer), size, count)
             ? static_cast<int>(count)
             : MBEDTLS_ERR_SSL_CONN_EOF;
}

class MbedTLSStream : public http::Stream {
public:
  explicit MbedTLSStream(std::unique_ptr<Transport> transport)
      : transport(std::move(transport)) {
    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&config);
    mbedtls_x509_crt_init(&roots);
  }

  ~MbedTLSStream() override {
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&config);
    mbedtls_x509_crt_free(&roots);
  }

  MbedTLSStream(const MbedTLSStream &) = delete;
  MbedTLSStream &operator=(const MbedTLSStream &) = delete;

  http::Result connect(const std::string &host, const Trust &trust,
                       http::Clock::time_point deadline, std::string &error) {
    transport->start(deadline);

    if (psa_crypto_init() != PSA_SUCCESS) {
      error = "cannot start the crypto code of Mbed TLS";
      return http::RESULT_FAILED;
    }

    int code = mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_CLIENT,
                                           MBEDTLS_SSL_TRANSPORT_STREAM,
                                           MBEDTLS_SSL_PRESET_DEFAULT);

    if (code != 0) {
      error = describe(code);
      return http::RESULT_FAILED;
    }

    // The size includes the zero at the end. The result is the number of
    // certificates that could not be read.
    if (!trust.bySystem &&
        (mbedtls_x509_crt_parse(
             &roots,
             reinterpret_cast<const unsigned char *>(trust.roots.c_str()),
             trust.roots.size() + 1) < 0 ||
         roots.version == 0)) {
      error = "cannot read the root certificates";
      return http::RESULT_FAILED;
    }

    mbedtls_ssl_conf_min_tls_version(&config, MBEDTLS_SSL_VERSION_TLS1_2);
    // The system checks the chain after the handshake.
    mbedtls_ssl_conf_authmode(&config, trust.bySystem
                                           ? MBEDTLS_SSL_VERIFY_OPTIONAL
                                           : MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&config, &roots, nullptr);
#if MBEDTLS_VERSION_MAJOR < 4
    mbedtls_ssl_conf_rng(&config, getRandom, nullptr);
#endif
    code = mbedtls_ssl_setup(&ssl, &config);

    if (code == 0)
      code = mbedtls_ssl_set_hostname(&ssl, host.c_str());

    if (code != 0) {
      error = describe(code);
      return http::RESULT_FAILED;
    }

    mbedtls_ssl_set_bio(&ssl, transport.get(), sendData, receiveData, nullptr);

    do
      code = mbedtls_ssl_handshake(&ssl);
    while (mayContinue(code) && http::Clock::now() < deadline);

    if (code == 0)
      return trust.bySystem ? checkBySystem(host, deadline, error)
                            : http::RESULT_OK;

    if (code == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED) {
      error = "the certificate of the server is not valid: " +
              describeCertificate(mbedtls_ssl_get_verify_result(&ssl));
      return http::RESULT_UNTRUSTED;
    }

    return explain(code, error);
  }

  http::Result read(char *buffer, size_t size, size_t &count,
                    http::Clock::time_point deadline,
                    std::string &error) override {
    transport->start(deadline);
    count = 0;
    int code;

    do
      code = mbedtls_ssl_read(&ssl, reinterpret_cast<unsigned char *>(buffer),
                              size);
    while (mayContinue(code) && http::Clock::now() < deadline);

    if (code > 0) {
      count = static_cast<size_t>(code);
      return http::RESULT_OK;
    }

    return code == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY ? http::RESULT_OK
                                                     : explain(code, error);
  }

  http::Result write(const char *data, size_t size,
                     http::Clock::time_point deadline,
                     std::string &error) override {
    transport->start(deadline);

    while (size) {
      const int code = mbedtls_ssl_write(
          &ssl, reinterpret_cast<const unsigned char *>(data), size);

      if (code <= 0)
        return explain(code, error);

      data += code;
      size -= static_cast<size_t>(code);
    }

    return http::RESULT_OK;
  }

  http::Result close(http::Clock::time_point deadline,
                     std::string &error) override {
    transport->start(deadline);
    const int code = mbedtls_ssl_close_notify(&ssl);
    return code == 0 ? http::RESULT_OK : explain(code, error);
  }

private:
  // Results that are no errors: after a message that is not data.
  static bool mayContinue(int code) {
#ifdef MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
    if (code == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET)
      return true;
#endif
    return code == MBEDTLS_ERR_SSL_WANT_READ ||
           code == MBEDTLS_ERR_SSL_WANT_WRITE;
  }

  http::Result explain(int code, std::string &error) const {
    if (mayContinue(code)) {
      error.clear();
      return http::RESULT_TIMED_OUT;
    }

    return transport->explain(describe(code), error);
  }

  // The lines of Mbed TLS for the flags as one.
  static std::string describeCertificate(uint32_t flags) {
    char text[1000];
    const int size =
        mbedtls_x509_crt_verify_info(text, sizeof(text), "", flags);
    std::string result = size > 0 ? text : "unknown reason";

    while (!result.empty() && result.back() == '\n')
      result.pop_back();

    for (size_t at = 0; (at = result.find('\n', at)) != std::string::npos;)
      result.replace(at, 1, ", ");

    return result;
  }

  http::Result checkBySystem(const std::string &host,
                             http::Clock::time_point deadline,
                             std::string &error) {
    std::vector<util::Bytes> chain;

    for (const mbedtls_x509_crt *certificate = mbedtls_ssl_get_peer_cert(&ssl);
         certificate; certificate = certificate->next) {
      const mbedtls_x509_buf &raw = certificate->raw;
      chain.push_back(util::Bytes(raw.p, raw.p + raw.len));
    }

    if (!chain.empty() &&
        platform::checkServerChain(chain, host,
                                   http::getRemainingTime(deadline), error))
      return http::RESULT_OK;

    error = "the certificate of the server is not valid: " + error;
    return http::RESULT_UNTRUSTED;
  }

  const std::unique_ptr<Transport> transport;
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config config;
  mbedtls_x509_crt roots;
};

class MbedTLSBackend : public Backend {
public:
  const char *getName() const override { return "mbedtls"; }

  std::string getLibraryVersion() const override {
    const unsigned version = mbedtls_version_get_number();
    return "Mbed TLS " + std::to_string(version >> 24) + "." +
           std::to_string(version >> 16 & 0xff) + "." +
           std::to_string(version >> 8 & 0xff);
  }

  http::Result connect(std::unique_ptr<Transport> transport,
                       const std::string &host, const Trust &trust,
                       http::Clock::time_point deadline,
                       std::unique_ptr<http::Stream> &stream,
                       std::string &error) const override {
    std::unique_ptr<MbedTLSStream> result(
        new MbedTLSStream(std::move(transport)));
    const http::Result status = result->connect(host, trust, deadline, error);

    if (status == http::RESULT_OK)
      stream = std::move(result);

    return status;
  }
};

} // unnamed namespace

const Backend &getBackend() {
  static const MbedTLSBackend Instance;
  return Instance;
}

bool checkLibraryVersion(std::string &error) {
  // The structures in the headers may have another size in another minor
  // version.
  if (mbedtls_version_get_number() >> 16 == MBEDTLS_VERSION_NUMBER >> 16)
    return true;

  error = "the headers are those of Mbed TLS " MBEDTLS_VERSION_STRING
          ", but the library is " + getBackend().getLibraryVersion();
  return false;
}

} // namespace mbedtls
} // namespace tls
