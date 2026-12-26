// The CA certificates of the host for the libcurl of OPTLIBS (curl.sh). CURL_CA_BUNDLE, SSL_CERT_FILE and
// SSL_CERT_DIR, which the curl tool reads, come first. Without any of the files the first one is returned, so that
// the handshake fails with a message that names it. Verification is never turned off.
#include "../corefoundation/host-certificates.h"

const char* emu_curl_ca_file(void) {
  const char* f = emu_ca_env("CURL_CA_BUNDLE");

  if (!f)
    f = emu_ca_env("SSL_CERT_FILE");
  if (f || emu_ca_env("SSL_CERT_DIR"))
    return f;

  f = emu_ca_found_file();

  if (f)
    return f;

  return access(emu_ca_dir, R_OK) ? emu_ca_files[0] : 0;
}

const char* emu_curl_ca_path(void) {
  if (emu_ca_env("CURL_CA_BUNDLE") || emu_ca_env("SSL_CERT_FILE"))
    return 0;
  if (emu_ca_env("SSL_CERT_DIR"))
    return emu_ca_env("SSL_CERT_DIR");
  return emu_ca_found_file() || access(emu_ca_dir, R_OK) ? 0 : emu_ca_dir;
}
