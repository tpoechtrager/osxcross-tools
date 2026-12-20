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

// The test of the system LZFSE library (see ../system-probe.sh): it decodes
// two streams that are written by hand (a stored block and an LZVN block, as
// the decoder of the tool uses them), and compresses and decodes the fixed
// buffer of probe-data.h through compress/lzfse.cpp. The tool only decodes,
// so the bytes of the compressor are not compared with those of the pinned
// version.
//
// "probe" prints "liblzfse" and exits with 0 if everything is right.
// Otherwise it prints the reason and exits with 1.

#include "common/formats/third_party/probe-data.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "common/formats/compress/lzfse.h"

namespace {

int fail(const std::string &reason) {
  printf("%s\n", reason.c_str());
  return 1;
}

void put32(std::vector<uint8_t> &out, uint32_t value) {
  for (int i = 0; i < 4; i++)
    out.push_back(static_cast<uint8_t>(value >> (8 * i)));
}

bool decode(const std::vector<uint8_t> &in, size_t size,
            std::vector<uint8_t> &out) {
  out.assign(size + 1, 0);
  size_t produced = 0;
  std::string error;

  if (!compress::decodeLzfse(in.data(), in.size(), out.data(), out.size(),
                             produced, error))
    return false;

  out.resize(produced);
  return true;
}

} // namespace

int main() {
  if (!compress::lzfseAvailable())
    return fail("the test was built without the define OSXCROSS_TOOLS_LZFSE");

  const std::string text = probe::knownText();
  std::vector<uint8_t> out;

  // "bvx-": the size, the bytes. Then the end block.
  std::vector<uint8_t> stored = {'b', 'v', 'x', '-'};
  put32(stored, static_cast<uint32_t>(text.size()));
  stored.insert(stored.end(), text.begin(), text.end());
  stored.insert(stored.end(), {'b', 'v', 'x', '$'});

  if (!decode(stored, text.size(), out) ||
      std::string(out.begin(), out.end()) != text)
    return fail("cannot decode a stored block");

  // "bvxn": the size, the size of the LZVN data, the data. Seven literal
  // bytes, a match of 8 at distance 7, and the end opcode.
  const std::vector<uint8_t> lzvn = {0xe7, 'a', 'b', 'c', 'd', 'e', 'f', 'g',
                                     0x28, 0x07, 0x06, 0, 0, 0, 0, 0, 0, 0};
  std::vector<uint8_t> block = {'b', 'v', 'x', 'n'};
  put32(block, 15);
  put32(block, static_cast<uint32_t>(lzvn.size()));
  block.insert(block.end(), lzvn.begin(), lzvn.end());
  block.insert(block.end(), {'b', 'v', 'x', '$'});

  if (!decode(block, 15, out) ||
      std::string(out.begin(), out.end()) != "abcdefgabcdefga")
    return fail("cannot decode an LZVN block");

  std::vector<uint8_t> broken = stored;
  broken.resize(broken.size() - 10);

  if (decode(broken, text.size(), out))
    return fail("a cut-off stream is not found");

  // The data of the tool's tests, through the compressor of the library.
  const std::vector<uint8_t> data = probe::testData();
  std::vector<uint8_t> packed;
  std::string error;

  if (!compress::encodeLzfse(data.data(), data.size(), packed, error))
    return fail("cannot compress the test data: " + error);

  if (!decode(packed, data.size(), out) || out != data)
    return fail("cannot decode the test data that it compressed");

  printf("liblzfse\n");
  return 0;
}
