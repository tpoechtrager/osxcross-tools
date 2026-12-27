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

#include "common/formats/compress/lzvn.h"

namespace compress {

namespace {

enum OpcodeKind {
  SMALL_DISTANCE,
  MEDIUM_DISTANCE,
  LARGE_DISTANCE,
  PREVIOUS_DISTANCE,
  SMALL_MATCH,
  LARGE_MATCH,
  SMALL_LITERAL,
  LARGE_LITERAL,
  NO_OPERATION,
  END_OF_STREAM,
  UNDEFINED
};

OpcodeKind classify(uint8_t opcode) {
  if (opcode >= 0xe0) {
    if (opcode < 0xf0)
      return opcode == 0xe0 ? LARGE_LITERAL : SMALL_LITERAL;

    return opcode == 0xf0 ? LARGE_MATCH : SMALL_MATCH;
  }

  if (opcode >= 0xa0 && opcode < 0xc0)
    return MEDIUM_DISTANCE;

  // 01110xxx and 0111xxxx (M would be 9 or more after a literal of 1),
  // and 1101xxxx, have no meaning.
  if ((opcode >= 0x70 && opcode < 0x80) || (opcode >= 0xd0 && opcode < 0xe0))
    return UNDEFINED;

  switch (opcode & 7) {
  case 7:
    return LARGE_DISTANCE;
  case 6:
    if (opcode >= 0x40)
      return PREVIOUS_DISTANCE;

    // No literals with the previous distance: those opcodes are used for
    // the end of the stream and the no-operation bytes.
    return opcode == 0x06 ? END_OF_STREAM
                          : (opcode == 0x0e || opcode == 0x16) ? NO_OPERATION
                                                               : UNDEFINED;
  default:
    return SMALL_DISTANCE;
  }
}

} // unnamed namespace

bool decodeLzvn(const uint8_t *in, size_t inSize, uint8_t *out,
                size_t outCapacity, size_t &outSize, std::string &error) {
  size_t pos = 0;
  size_t written = 0;
  size_t distance = 0;
  outSize = 0;

  for (;;) {
    if (pos >= inSize) {
      error = "truncated LZVN data";
      outSize = written;
      return false;
    }

    const uint8_t opcode = in[pos];
    size_t literal = 0, match = 0, length = 1;
    const OpcodeKind kind = classify(opcode);

    switch (kind) {
    case SMALL_DISTANCE:
    case LARGE_DISTANCE:
    case PREVIOUS_DISTANCE:
      literal = opcode >> 6;
      match = ((opcode >> 3) & 7) + 3;
      length = kind == SMALL_DISTANCE ? 2 : kind == LARGE_DISTANCE ? 3 : 1;

      if (inSize - pos < length) {
        error = "truncated LZVN data";
        outSize = written;
        return false;
      }

      if (kind == SMALL_DISTANCE)
        distance = (static_cast<size_t>(opcode & 7) << 8) | in[pos + 1];
      else if (kind == LARGE_DISTANCE)
        distance = in[pos + 1] | (static_cast<size_t>(in[pos + 2]) << 8);

      break;

    case MEDIUM_DISTANCE: {
      literal = (opcode >> 3) & 3;
      length = 3;

      if (inSize - pos < length) {
        error = "truncated LZVN data";
        outSize = written;
        return false;
      }

      const size_t second = in[pos + 1];
      match = (((static_cast<size_t>(opcode) & 7) << 2) | (second & 3)) + 3;
      distance = (second >> 2) | (static_cast<size_t>(in[pos + 2]) << 6);
      break;
    }

    case SMALL_MATCH:
      match = opcode & 15;
      break;

    case LARGE_MATCH:
      length = 2;

      if (inSize - pos < length) {
        error = "truncated LZVN data";
        outSize = written;
        return false;
      }

      match = static_cast<size_t>(in[pos + 1]) + 16;
      break;

    case SMALL_LITERAL:
      literal = opcode & 15;
      break;

    case LARGE_LITERAL:
      length = 2;

      if (inSize - pos < length) {
        error = "truncated LZVN data";
        outSize = written;
        return false;
      }

      literal = static_cast<size_t>(in[pos + 1]) + 16;
      break;

    case NO_OPERATION:
      pos += 1;
      continue;

    case END_OF_STREAM:
      // The opcode and seven zero bytes.
      if (inSize - pos < 8) {
        error = "truncated LZVN data";
        outSize = written;
        return false;
      }

      for (size_t i = 1; i < 8; i++) {
        if (in[pos + i] != 0) {
          error = "invalid end of an LZVN stream";
          outSize = written;
          return false;
        }
      }

      outSize = written;
      return true;

    default:
      error = "invalid LZVN opcode";
      outSize = written;
      return false;
    }

    pos += length;

    if (literal > inSize - pos) {
      error = "truncated LZVN data";
      outSize = written;
      return false;
    }

    if (literal > outCapacity - written) {
      error = "output too large";
      outSize = written;
      return false;
    }

    for (size_t i = 0; i < literal; i++)
      out[written++] = in[pos++];

    if (match == 0)
      continue;

    if (distance == 0 || distance > written) {
      error = "invalid LZVN match distance";
      outSize = written;
      return false;
    }

    if (match > outCapacity - written) {
      error = "output too large";
      outSize = written;
      return false;
    }

    for (size_t i = 0; i < match; i++, written++)
      out[written] = out[written - distance];
  }
}

} // namespace compress
