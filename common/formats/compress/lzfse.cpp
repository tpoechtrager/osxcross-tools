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

#include "common/formats/compress/lzfse.h"

#include <cstring>

#ifdef OSXCROSS_TOOLS_LZFSE
#include <lzfse.h>

#include "common/formats/compress/lzvn.h"
#endif

namespace compress {

#ifdef OSXCROSS_TOOLS_LZFSE

namespace {

uint32_t load32(const uint8_t *p) {
  return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 |
         static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24;
}

// True if the LZVN data ends without giving a byte.
bool isEmptyLzvn(const uint8_t *in, size_t size) {
  uint8_t unused;
  size_t produced = 0;
  std::string error;
  return decodeLzvn(in, size, &unused, 0, produced, error) && produced == 0;
}

// The library returns 0 for an error and for data that has no bytes in it, so
// a result of 0 is checked here: a stream of empty stored and LZVN blocks
// and the end block is valid. Blocks of the other kinds with no bytes are not
// recognized.
bool isEmptyStream(const uint8_t *in, size_t size) {
  size_t pos = 0;

  while (size - pos >= 4) {
    if (memcmp(in + pos, "bvx$", 4) == 0)
      return true;

    if (memcmp(in + pos, "bvx-", 4) == 0 && size - pos >= 8 &&
        load32(in + pos + 4) == 0) {
      pos += 8;
    } else if (memcmp(in + pos, "bvxn", 4) == 0 && size - pos >= 12 &&
               load32(in + pos + 4) == 0 &&
               load32(in + pos + 8) <= size - pos - 12 &&
               isEmptyLzvn(in + pos + 12, load32(in + pos + 8))) {
      pos += 12 + load32(in + pos + 8);
    } else {
      return false;
    }
  }

  return false;
}

} // unnamed namespace

bool lzfseAvailable() { return true; }

const char *lzfseUnavailableReason() { return ""; }

bool decodeLzfse(const uint8_t *in, size_t inSize, uint8_t *out,
                 size_t outCapacity, size_t &outSize, std::string &error) {
  outSize = 0;

  if (inSize < 4) {
    error = "truncated LZFSE data";
    return false;
  }

  const size_t produced =
      lzfse_decode_buffer(out, outCapacity, in, inSize, nullptr);

  if (produced == 0) {
    if (isEmptyStream(in, inSize))
      return true;

    error = "corrupt or cut-off LZFSE data";
    return false;
  }

  outSize = produced;

  if (produced == outCapacity) {
    error = "output too large";
    return false;
  }

  return true;
}

bool encodeLzfse(const uint8_t *data, size_t size, std::vector<uint8_t> &out,
                 std::string &error) {
  // Incompressible data grows a little: the end block and a header.
  out.assign(size + size / 8 + 1024, 0);
  const size_t produced = lzfse_encode_buffer(out.data(), out.size(), data,
                                              size, nullptr);

  if (produced == 0 && size != 0) {
    out.clear();
    error = "cannot encode the data";
    return false;
  }

  if (size == 0) {
    static const uint8_t End[4] = {'b', 'v', 'x', '$'};
    out.assign(End, End + sizeof(End));
    return true;
  }

  out.resize(produced);
  return true;
}

#else

bool lzfseAvailable() { return false; }

const char *lzfseUnavailableReason() {
  return "LZFSE is not part of this build; build with LZFSE=1";
}

bool decodeLzfse(const uint8_t *, size_t, uint8_t *, size_t, size_t &outSize,
                 std::string &error) {
  outSize = 0;
  error = lzfseUnavailableReason();
  return false;
}

bool encodeLzfse(const uint8_t *, size_t, std::vector<uint8_t> &out,
                 std::string &error) {
  out.clear();
  error = lzfseUnavailableReason();
  return false;
}

#endif

} // namespace compress
