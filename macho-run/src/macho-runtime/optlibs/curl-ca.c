/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// The CA certificates of the host for the libcurl of OPTLIBS (curl.sh). CURL_CA_BUNDLE, SSL_CERT_FILE and
// SSL_CERT_DIR, which the curl tool reads, come first. Without any of the files the first one is returned, so that
// the handshake fails with a message that names it. Verification is never turned off.
#include "../corefoundation/host-certificates.h"

const char* mrun_curl_ca_file(void) {
  const char* f = mrun_ca_env("CURL_CA_BUNDLE");

  if (!f)
    f = mrun_ca_env("SSL_CERT_FILE");
  if (f || mrun_ca_env("SSL_CERT_DIR"))
    return f;

  f = mrun_ca_found_file();

  if (f)
    return f;

  return access(mrun_ca_dir, R_OK) ? mrun_ca_files[0] : 0;
}

const char* mrun_curl_ca_path(void) {
  if (mrun_ca_env("CURL_CA_BUNDLE") || mrun_ca_env("SSL_CERT_FILE"))
    return 0;
  if (mrun_ca_env("SSL_CERT_DIR"))
    return mrun_ca_env("SSL_CERT_DIR");
  return mrun_ca_found_file() || access(mrun_ca_dir, R_OK) ? 0 : mrun_ca_dir;
}
