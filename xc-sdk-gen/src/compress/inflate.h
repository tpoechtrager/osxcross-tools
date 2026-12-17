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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#ifndef XC_SDK_GEN_COMPRESS_INFLATE_H
#define XC_SDK_GEN_COMPRESS_INFLATE_H

// A decoder for deflate (RFC 1951) and zlib (RFC 1950) data. It works on
// pieces: the input may arrive in any sizes, and the output goes into
// buffers of any size. It holds a window of 32 KiB, nothing else grows with
// the data.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace compress {

class Inflater {
public:
  enum Format {
    ZLIB, // a 2 byte header, deflate data and the Adler-32 of the output
    RAW   // deflate data only
  };

  enum Status {
    NEED_INPUT,  // all of the input is used; call again with more
    NEED_OUTPUT, // the output buffer is full; call again with a new one
    DONE,        // the end of the data; the output is complete
    FAILED       // see error()
  };

  explicit Inflater(Format format);
  ~Inflater();

  Inflater(const Inflater &) = delete;
  Inflater &operator=(const Inflater &) = delete;

  // Decodes from in[0, inSize) into out[0, outSize). On return, 'inSize'
  // is the number of input bytes that were used and 'outSize' the number of
  // bytes written. After DONE, the bytes after the end of the data are
  // not used. A zlib stream needs the Adler-32 at its end to match.
  //
  // With NEED_INPUT, the input that was not used (fewer than 512 bytes: a
  // symbol, or the tables of a block that are not complete yet) must be
  // passed again, followed by the next piece. With NEED_OUTPUT, call again
  // with the unused input and a new buffer; it is used up first.
  Status inflate(const uint8_t *in, size_t &inSize, uint8_t *out,
                 size_t &outSize);

  // The reason of the last FAILED; a lower case text without a period.
  const std::string &error() const;

  // The number of bytes written so far.
  uint64_t totalOut() const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};

// Decodes all of 'data' into 'out'. Fails if the data is corrupt or ends too
// early, or if the result would be larger than 'maxSize'. 'used' (if not
// null) receives the number of input bytes that the data took, which is
// less than 'size' if something follows it.
bool inflateAll(Inflater::Format format, const uint8_t *data, size_t size,
                std::vector<uint8_t> &out, size_t maxSize, std::string &error,
                size_t *used = nullptr);

} // namespace compress

#endif // XC_SDK_GEN_COMPRESS_INFLATE_H
