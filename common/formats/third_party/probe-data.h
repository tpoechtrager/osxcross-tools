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

#ifndef OSXCROSS_COMMON_FORMATS_THIRD_PARTY_PROBE_DATA_H
#define OSXCROSS_COMMON_FORMATS_THIRD_PARTY_PROBE_DATA_H

// The test data of the probes of system-probe.sh: 224 KiB that are made the
// same way on every machine. The probes compress them with the library at
// the levels of the tool and compare the SHA-256 of the result with the
// bytes that the pinned version of the library gives, because the tarballs
// of the tool must not depend on the library version of the machine.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace probe {

// The text that the known-answer streams of the probes decode to.
inline std::string knownText() {
  std::string text;

  for (int i = 0; i < 40; i++)
    text += "xc-sdk-gen probe 0123456789\n";

  return text;
}

inline std::vector<uint8_t> testData() {
  static const char *const Words[] = {
      "include", "static", "return",   "buffer", "string", "config",
      "version", "length", "compress", "stream", "header", "offset",
      "Library", "SDK",    "Frameworks", "usr/lib", "Xcode", "macOS"};
  uint32_t state = 12345;
  std::vector<uint8_t> data;

  auto next = [&state]() {
    state = state * 1664525u + 1013904223u;
    return state >> 16;
  };

  // Text: compresses well, with matches at many distances.
  while (data.size() < 64u << 10) {
    const std::string word = Words[next() % (sizeof(Words) / sizeof(*Words))];
    data.insert(data.end(), word.begin(), word.end());
    data.push_back(next() % 7 == 0 ? '\n' : ' ');
  }

  // Random bytes: the encoders store them as they are.
  for (size_t i = 0; i < 32u << 10; i++)
    data.push_back(static_cast<uint8_t>(next()));

  // A block that repeats with a changed byte every 256 bytes.
  std::vector<uint8_t> block(4096);

  for (uint8_t &byte : block)
    byte = static_cast<uint8_t>(next());

  for (int round = 0; round < 8; round++) {
    for (size_t i = 0; i < block.size(); i += 256)
      block[i] = static_cast<uint8_t>(next());

    data.insert(data.end(), block.begin(), block.end());
  }

  data.insert(data.end(), 16u << 10, 0);

  // Bytes with a skewed distribution.
  for (size_t i = 0; i < 80u << 10; i++)
    data.push_back(static_cast<uint8_t>(next() & 0x0f));

  return data;
}

} // namespace probe

#endif // OSXCROSS_COMMON_FORMATS_THIRD_PARTY_PROBE_DATA_H
