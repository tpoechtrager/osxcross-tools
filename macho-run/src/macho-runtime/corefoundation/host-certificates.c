/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// The CA certificates of the host from its PEM files. Only CERTIFICATE blocks count: a TRUSTED CERTIFICATE of OpenSSL
// can restrict what a CA is trusted for, which would be lost here.
#include "host-certificates.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

// Larger files are not read; the bundles of hosts have a few hundred KB.
#define MAX_FILE (16 << 20)

static int base64(char c) {
  if (c >= 'A' && c <= 'Z')
    return c - 'A';
  if (c >= 'a' && c <= 'z')
    return c - 'a' + 26;
  if (c >= '0' && c <= '9')
    return c - '0' + 52;
  return c == '+' ? 62 : c == '/' ? 63 : -1;
}

// Decodes the text in place and returns its size, or 0 if it is not base64.
static size_t decode(char* text, const char* end) {
  uint8_t* out = (uint8_t*)text;
  uint32_t bits = 0;
  size_t size = 0, digits = 0, padding = 0;

  for (const char* p = text; p < end; p++) {
    if (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
      continue;

    if (*p == '=') {
      padding++;
      continue;
    }

    int v = base64(*p);

    if (v < 0 || padding)
      return 0;

    bits = bits << 6 | (uint32_t)v;

    if (++digits % 4 == 0) {
      out[size++] = (uint8_t)(bits >> 16);
      out[size++] = (uint8_t)(bits >> 8);
      out[size++] = (uint8_t)bits;
    }
  }

  if (padding > 2 || (digits + padding) % 4)
    return 0;

  if (digits % 4 == 2)
    out[size++] = (uint8_t)(bits >> 4);

  if (digits % 4 == 3) {
    out[size++] = (uint8_t)(bits >> 10);
    out[size++] = (uint8_t)(bits >> 2);
  }

  return size;
}

static void read_pem(char* text, void (*add)(void*, const uint8_t*, size_t), void* context) {
  static const char begin[] = "-----BEGIN CERTIFICATE-----", end[] = "-----END CERTIFICATE-----";

  for (char* p = text; (p = strstr(p, begin));) {
    p += sizeof begin - 1;

    // The next line of dashes has to be the END of this block, or the block is skipped.
    char* stop = strstr(p, "-----");

    if (!stop)
      return;

    if (strncmp(stop, end, sizeof end - 1)) {
      p = stop;
      continue;
    }

    size_t size = decode(p, stop);

    if (size)
      add(context, (const uint8_t*)p, size);

    p = stop + sizeof end - 1;
  }
}

static void read_file(const char* path, void (*add)(void*, const uint8_t*, size_t), void* context) {
  struct stat st;

  // Only regular files: opening a FIFO would wait for a writer.
  if (stat(path, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > MAX_FILE)
    return;

  FILE* f = fopen(path, "r");

  if (!f)
    return;

  char* text = malloc((size_t)st.st_size + 1);

  if (text) {
    size_t n = fread(text, 1, (size_t)st.st_size, f);

    text[n] = 0;
    read_pem(text, add, context);
    free(text);
  }

  fclose(f);
}

static void read_dir(const char* path, void (*add)(void*, const uint8_t*, size_t), void* context) {
  DIR* dir = opendir(path);

  if (!dir)
    return;

  for (struct dirent* e; (e = readdir(dir));) {
    char file[4096];

    if (e->d_name[0] != '.' && (size_t)snprintf(file, sizeof file, "%s/%s", path, e->d_name) < sizeof file)
      read_file(file, add, context);
  }

  closedir(dir);
}

void mrun_host_certificates(void (*add)(void*, const uint8_t*, size_t), void* context) {
  const char* file = mrun_ca_env("SSL_CERT_FILE");
  const char* dirs = mrun_ca_env("SSL_CERT_DIR");

  if (!file && !dirs) {
    file = mrun_ca_found_file();

    if (!file)
      dirs = mrun_ca_dir;
  }

  if (file)
    read_file(file, add, context);

  // SSL_CERT_DIR is a list separated by colons, as for OpenSSL.
  while (dirs && *dirs) {
    size_t n = strcspn(dirs, ":");
    char dir[4096];

    if (n && n < sizeof dir) {
      memcpy(dir, dirs, n);
      dir[n] = 0;
      read_dir(dir, add, context);
    }

    dirs += n + (dirs[n] == ':');
  }
}
