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

#include "common/formats/compress/lzbitmap.h"

#include <algorithm>
#include <cstring>

namespace compress {

namespace {

const size_t MaxChunkOutput = 32768;
const size_t ChunkHeaderSize = 6;
const size_t CompressedHeaderSize = 15;
const size_t TableSize = 17;
const unsigned TableEntries = 12;
const unsigned RepeatToken = 15;

size_t read24(const uint8_t *p) {
  return p[0] | (static_cast<size_t>(p[1]) << 8) |
         (static_cast<size_t>(p[2]) << 16);
}

// The bytes of one of the areas of a chunk that are not read yet.
struct Area {
  const uint8_t *at;
  const uint8_t *end;

  size_t left() const { return static_cast<size_t>(end - at); }
};

// The tokens of a chunk, the low half of a byte first.
struct Tokens {
  const uint8_t *data;
  size_t position;
  size_t count;

  bool peek(unsigned &token) const {
    if (position >= count)
      return false;

    token = (data[position / 2] >> (4 * (position % 2))) & 15;
    return true;
  }

  bool next(unsigned &token) {
    if (!peek(token))
      return false;

    position++;
    return true;
  }
};

struct TableEntry {
  unsigned bitmap;
  unsigned periodSize;
};

// Copies 'size' bytes from 'distance' back, which may overlap. The output is
// then periodic, so that the distance can double.
void copyBack(uint8_t *to, size_t distance, size_t size) {
  while (size != 0) {
    const size_t part = std::min(size, distance);
    memcpy(to, to - distance, part);
    to += part;
    size -= part;
    distance += part;
  }
}

// Writes the 'count' bytes (at most 8) of a group to 'to', which has 'history'
// bytes of output before it.
bool writeGroup(unsigned bitmap, size_t period, size_t history, Area &literals,
                uint8_t *to, size_t count, std::string &error) {
  // Whole groups whose copied bytes do not come from the group itself.
  if (count == 8 && literals.left() >= 8 &&
      (bitmap == 0xff || (period >= 8 && period <= history))) {
    if (bitmap == 0xff) {
      memcpy(to, literals.at, 8);
      literals.at += 8;
      return true;
    }

    memcpy(to, to - period, 8);

    for (; bitmap != 0; bitmap &= bitmap - 1)
      to[__builtin_ctz(bitmap)] = *literals.at++;

    return true;
  }

  for (size_t i = 0; i < count; i++) {
    if (bitmap & (1u << i)) {
      if (literals.left() == 0) {
        error = "truncated LZBITMAP literals";
        return false;
      }

      to[i] = *literals.at++;
    } else {
      if (period > history + i) {
        error = "invalid LZBITMAP period";
        return false;
      }

      to[i] = *(to + i - period);
    }
  }

  return true;
}

// Decodes a compressed chunk of 'size' bytes into out[written, written +
// outSize); out[0, written) are the bytes of the chunks before.
bool decodeChunk(const uint8_t *chunk, size_t size, uint8_t *out,
                 size_t written, size_t outSize, std::string &error) {
  if (size < CompressedHeaderSize + TableSize) {
    error = "truncated LZBITMAP chunk";
    return false;
  }

  const size_t periodsAt = read24(chunk + 6);
  const size_t bitmapsAt = read24(chunk + 9);
  const size_t tokensAt = read24(chunk + 12);
  const size_t tableAt = size - TableSize;

  if (periodsAt < CompressedHeaderSize || bitmapsAt < periodsAt ||
      tokensAt < bitmapsAt || tableAt < tokensAt) {
    error = "invalid LZBITMAP chunk offsets";
    return false;
  }

  Area literals = {chunk + CompressedHeaderSize, chunk + periodsAt};
  Area periods = {chunk + periodsAt, chunk + bitmapsAt};
  Area bitmaps = {chunk + bitmapsAt, chunk + tokensAt};
  Tokens tokens = {chunk + tokensAt, 0, (tableAt - tokensAt) * 2};
  TableEntry table[TableEntries];

  for (unsigned i = 0; i < TableEntries; i++) {
    const size_t bit = i * 10;
    const uint8_t *at = chunk + tableAt + bit / 8;
    const unsigned entry = (at[0] | (at[1] << 8)) >> (bit % 8);
    table[i].bitmap = entry & 0xff;
    table[i].periodSize = (entry >> 8) & 3;

    if (table[i].periodSize == 3) {
      error = "invalid LZBITMAP table";
      return false;
    }
  }

  size_t period = 8;
  size_t done = 0;

  while (done < outSize) {
    unsigned token, next;

    if (!tokens.next(token)) {
      error = "truncated LZBITMAP tokens";
      return false;
    }

    if (token == RepeatToken) {
      error = "invalid LZBITMAP token";
      return false;
    }

    size_t repeat = 1;

    if (outSize - done > 8 && tokens.peek(next) && next == RepeatToken) {
      tokens.position++;
      repeat = 4;

      do {
        if (!tokens.next(next)) {
          error = "truncated LZBITMAP tokens";
          return false;
        }

        // Saturates; a chunk has fewer groups.
        repeat = std::min(repeat + next, MaxChunkOutput);
      } while (next == RepeatToken);
    }

    for (; repeat != 0 && done < outSize; repeat--) {
      unsigned bitmap, periodSize;

      if (token < 3) {
        if (bitmaps.left() == 0) {
          error = "truncated LZBITMAP bitmaps";
          return false;
        }

        bitmap = *bitmaps.at++;
        periodSize = token;
      } else {
        bitmap = table[token - 3].bitmap;
        periodSize = table[token - 3].periodSize;
      }

      if (periodSize != 0) {
        if (periods.left() < periodSize) {
          error = "truncated LZBITMAP periods";
          return false;
        }

        period = periods.at[0];

        if (periodSize == 2)
          period |= static_cast<size_t>(periods.at[1]) << 8;

        periods.at += periodSize;

        if (period == 0) {
          error = "invalid LZBITMAP period";
          return false;
        }
      }

      uint8_t *const to = out + written + done;

      // A run of copied bytes, which reads nothing more, in one piece. (Tokens
      // 0 to 2 read a bitmap each time.)
      if (token >= 3 && bitmap == 0 && periodSize == 0) {
        if (period > written + done) {
          error = "invalid LZBITMAP period";
          return false;
        }

        const size_t count = std::min(repeat * 8, outSize - done);
        copyBack(to, period, count);
        done += count;
        break;
      }

      const size_t count = std::min<size_t>(8, outSize - done);

      if (!writeGroup(bitmap, period, written + done, literals, to, count,
                      error))
        return false;

      done += count;
    }
  }

  // Bitmaps may be left: 14 of the 3546 LZBITMAP files of the OS cryptex of
  // macOS 27.3 have zero bytes that no token takes.
  if (literals.left() != 0 || periods.left() != 0) {
    error = "unused data in an LZBITMAP chunk";
    return false;
  }

  return true;
}

} // unnamed namespace

bool decodeLzbitmap(const uint8_t *in, size_t inSize, uint8_t *out,
                    size_t outCapacity, size_t &outSize, std::string &error) {
  outSize = 0;

  if (inSize < 4 || memcmp(in, "ZBM\x09", 4) != 0) {
    error = "not an LZBITMAP stream";
    return false;
  }

  size_t pos = 4;

  for (;;) {
    if (inSize - pos < ChunkHeaderSize) {
      error = "truncated LZBITMAP data";
      return false;
    }

    const uint8_t *const chunk = in + pos;
    const size_t size = read24(chunk);
    const size_t plain = read24(chunk + 3);

    if (size < ChunkHeaderSize || size > inSize - pos) {
      error = "truncated LZBITMAP data";
      return false;
    }

    if (plain == 0) {
      if (size != ChunkHeaderSize) {
        error = "invalid LZBITMAP end chunk";
        return false;
      }

      return true;
    }

    if (plain > MaxChunkOutput) {
      error = "invalid LZBITMAP chunk size";
      return false;
    }

    if (plain > outCapacity - outSize) {
      error = "output too large";
      return false;
    }

    if (size == plain + ChunkHeaderSize)
      memcpy(out + outSize, chunk + ChunkHeaderSize, plain);
    else if (!decodeChunk(chunk, size, out, outSize, plain, error))
      return false;

    outSize += plain;
    pos += size;
  }
}

} // namespace compress
