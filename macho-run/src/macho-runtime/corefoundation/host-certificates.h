/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// Where the CA certificates of the host are, for Security (host-certificates.c) and for the libcurl of OPTLIBS
// (optlibs/curl-ca.c).
#ifndef MACHO_RUN_HOST_CERTIFICATES_H
#define MACHO_RUN_HOST_CERTIFICATES_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>

// The first readable file is used: Debian, Arch and Alpine; Fedora; openSUSE; RHEL; BSD and macOS. Without any of
// them, the directory is.
static const char* const mrun_ca_files[] = {"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt",
                                            "/etc/ssl/ca-bundle.pem",
                                            "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem", "/etc/ssl/cert.pem"};
static const char mrun_ca_dir[] = "/etc/ssl/certs";

// An empty variable counts as unset.
static inline const char* mrun_ca_env(const char* name) {
  const char* v = getenv(name);
  return v && *v ? v : 0;
}

static inline const char* mrun_ca_found_file(void) {
  for (size_t i = 0; i < sizeof mrun_ca_files / sizeof *mrun_ca_files; i++)
    if (!access(mrun_ca_files[i], R_OK))
      return mrun_ca_files[i];
  return 0;
}

// Calls add with the DER data of every certificate in the files of SSL_CERT_FILE and SSL_CERT_DIR, or, with both
// unset, in those of the host. A set variable that names nothing readable gives no certificates from it, and never
// those of another file. The same certificate can come more than once. The data is only valid during the call.
void mrun_host_certificates(void (*add)(void* context, const uint8_t* der, size_t size), void* context);

#endif
