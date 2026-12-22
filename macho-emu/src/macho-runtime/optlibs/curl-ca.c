// The CA certificates of the host for the libcurl of OPTLIBS (curl.sh). CURL_CA_BUNDLE, SSL_CERT_FILE and
// SSL_CERT_DIR, which the curl tool reads, come first. Without any of the files the first one is returned, so that
// the handshake fails with a message that names it. Verification is never turned off.
#include <stdlib.h>
#include <unistd.h>

static const char* const files[] = {"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt",
                                    "/etc/ssl/cert.pem"};
static const char dir[] = "/etc/ssl/certs";

static const char* env(const char* name) {
  const char* v = getenv(name);
  return v && *v ? v : 0;
}

static const char* found_file(void) {
  for (size_t i = 0; i < sizeof files / sizeof *files; i++)
    if (!access(files[i], R_OK))
      return files[i];
  return 0;
}

const char* emu_curl_ca_file(void) {
  const char* f = env("CURL_CA_BUNDLE");

  if (!f)
    f = env("SSL_CERT_FILE");
  if (f || env("SSL_CERT_DIR"))
    return f;

  f = found_file();

  if (f)
    return f;

  return access(dir, R_OK) ? files[0] : 0;
}

const char* emu_curl_ca_path(void) {
  if (env("CURL_CA_BUNDLE") || env("SSL_CERT_FILE"))
    return 0;
  if (env("SSL_CERT_DIR"))
    return env("SSL_CERT_DIR");
  return found_file() || access(dir, R_OK) ? 0 : dir;
}
