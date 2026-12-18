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

// shasum [-a 1|256|384] <file>...
//
// Prints the digest of each file in the format of sha256sum:
// "<hex digest>  <file>". "-" reads the standard input. It exists for
// the build of xc-sdk-gen, which checks the SHA-256 of the libraries it
// downloads and builds this tool when the system has no sha256sum, shasum
// or sha256. It is built for the machine that runs the build, so it uses
// only the standard library and common/crypto/builtin/sha.cpp.

#include "common/crypto/builtin/sha.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

enum class Algorithm { SHA1, SHA256, SHA384 };

void usage() {
  std::fprintf(stderr, "usage: shasum [-a 1|256|384] <file>...\n");
}

template <class Hash>
bool digest(FILE *in, std::string &hex) {
  Hash hash;
  uint8_t buffer[65536];
  size_t got;

  while ((got = std::fread(buffer, 1, sizeof(buffer), in)) != 0)
    hash.update(buffer, got);

  if (std::ferror(in))
    return false;

  uint8_t out[Hash::DigestSize];
  hash.finish(out);
  hex.clear();

  for (uint8_t byte : out) {
    static const char Digits[] = "0123456789abcdef";
    hex += Digits[byte >> 4];
    hex += Digits[byte & 15];
  }

  return true;
}

bool digestOf(Algorithm algorithm, FILE *in, std::string &hex) {
  switch (algorithm) {
  case Algorithm::SHA1:
    return digest<crypto::builtin::Sha1>(in, hex);
  case Algorithm::SHA384:
    return digest<crypto::builtin::Sha384>(in, hex);
  case Algorithm::SHA256:
    break;
  }

  return digest<crypto::builtin::Sha256>(in, hex);
}

} // namespace

int main(int argc, char **argv) {
  Algorithm algorithm = Algorithm::SHA256;
  int first = 1;

  if (argc >= 2 && std::strncmp(argv[1], "-a", 2) == 0) {
    const char *value = argv[1][2] != '\0' ? argv[1] + 2 : nullptr;

    if (value == nullptr && argc >= 3) {
      value = argv[2];
      first = 3;
    } else {
      first = 2;
    }

    if (value != nullptr && std::strcmp(value, "1") == 0) {
      algorithm = Algorithm::SHA1;
    } else if (value != nullptr && std::strcmp(value, "256") == 0) {
      algorithm = Algorithm::SHA256;
    } else if (value != nullptr && std::strcmp(value, "384") == 0) {
      algorithm = Algorithm::SHA384;
    } else {
      usage();
      return 2;
    }
  }

  if (first >= argc) {
    usage();
    return 2;
  }

  int status = 0;

  for (int i = first; i < argc; i++) {
    const bool isStdin = std::strcmp(argv[i], "-") == 0;
    FILE *in = isStdin ? stdin : std::fopen(argv[i], "rb");
    std::string hex;

    if (in == nullptr || !digestOf(algorithm, in, hex)) {
      std::fprintf(stderr, "shasum: cannot read %s\n", argv[i]);
      status = 1;
    } else {
      std::printf("%s  %s\n", hex.c_str(), argv[i]);
    }

    if (in != nullptr && !isStdin)
      std::fclose(in);
  }

  return std::fflush(stdout) == 0 ? status : 1;
}
