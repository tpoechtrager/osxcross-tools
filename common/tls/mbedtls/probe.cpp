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

// The part of the test program (../probe/probe.h) for Mbed TLS.

#include <algorithm>

#include <mbedtls/pk.h>
#include <mbedtls/ssl.h>
#include <mbedtls/version.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

#include "common/tls/mbedtls/mbedtls.h"
#include "common/tls/probe/certificates.h"
#include "common/tls/probe/probe.h"

namespace tls {
namespace probe {

#ifdef MBEDTLS_SSL_SRV_C
namespace {

#if MBEDTLS_VERSION_MAJOR < 4
int getRandom(void *, unsigned char *out, size_t size) {
  return psa_generate_random(out, size) == PSA_SUCCESS ? 0 : -1;
}
#endif

int sendData(void *context, const unsigned char *data, size_t size) {
  static_cast<Server *>(context)->output.append(
      reinterpret_cast<const char *>(data), size);
  return static_cast<int>(size);
}

int receiveData(void *context, unsigned char *buffer, size_t size) {
  std::string &input = static_cast<Server *>(context)->input;
  size = std::min(size, input.size());

  if (size == 0)
    return MBEDTLS_ERR_SSL_WANT_READ;

  std::copy(input.begin(), input.begin() + static_cast<ptrdiff_t>(size),
            buffer);
  input.erase(0, size);
  return static_cast<int>(size);
}

class MbedTLSServer : public Server {
public:
  MbedTLSServer() {
    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&config);
    mbedtls_x509_crt_init(&certificate);
    mbedtls_pk_init(&key);
    psa_crypto_init();
    const auto *const keyText = reinterpret_cast<const unsigned char *>(Key);
    const size_t keySize = std::string(Key).size() + 1;
    // A failure shows in the handshake.
    mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_SERVER,
                                MBEDTLS_SSL_TRANSPORT_STREAM,
                                MBEDTLS_SSL_PRESET_DEFAULT);
    mbedtls_x509_crt_parse(
        &certificate, reinterpret_cast<const unsigned char *>(Certificate),
        std::string(Certificate).size() + 1);
#if MBEDTLS_VERSION_MAJOR < 4
    mbedtls_pk_parse_key(&key, keyText, keySize, nullptr, 0, getRandom,
                         nullptr);
    mbedtls_ssl_conf_rng(&config, getRandom, nullptr);
#else
    mbedtls_pk_parse_key(&key, keyText, keySize, nullptr, 0);
#endif
    mbedtls_ssl_conf_own_cert(&config, &certificate, &key);
    mbedtls_ssl_setup(&ssl, &config);
    mbedtls_ssl_set_bio(&ssl, this, sendData, receiveData, nullptr);
  }

  ~MbedTLSServer() override {
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&config);
    mbedtls_x509_crt_free(&certificate);
    mbedtls_pk_free(&key);
  }

  MbedTLSServer(const MbedTLSServer &) = delete;
  MbedTLSServer &operator=(const MbedTLSServer &) = delete;

  void run() override {
    unsigned char buffer[4096];

    // Does the handshake, too.
    for (int count;
         (count = mbedtls_ssl_read(&ssl, buffer, sizeof(buffer))) > 0;)
      received.append(buffer, buffer + count);
  }

  void write(const std::string &data) override {
    for (size_t at = 0; at < data.size();) {
      const int count = mbedtls_ssl_write(
          &ssl, reinterpret_cast<const unsigned char *>(data.data()) + at,
          data.size() - at);

      if (count <= 0)
        return;

      at += static_cast<size_t>(count);
    }
  }

  void close() override { mbedtls_ssl_close_notify(&ssl); }

private:
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config config;
  mbedtls_x509_crt certificate;
  mbedtls_pk_context key;
};

} // unnamed namespace

std::unique_ptr<Server> makeServer() {
  return std::unique_ptr<Server>(new MbedTLSServer);
}
#else
std::unique_ptr<Server> makeServer() { return std::unique_ptr<Server>(); }
#endif

const Backend &getBackend() { return mbedtls::getBackend(); }

bool checkLibraryVersion(std::string &error) {
  return mbedtls::checkLibraryVersion(error);
}

} // namespace probe
} // namespace tls
