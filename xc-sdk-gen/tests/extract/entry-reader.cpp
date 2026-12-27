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

#include "extract/entry-reader.h"

#include "test-framework/test.h"

namespace {

// An Apple Archive record of the path "a" without data.
std::string record(char type, uint16_t mode) {
  std::string fields = std::string("TYP1") + type;
  fields += std::string("PATP\x01\x00", 6) + "a";
  fields += "MOD2";
  fields += static_cast<char>(mode);
  fields += static_cast<char>(mode >> 8);
  const size_t size = 6 + fields.size();
  std::string out = "AA01";
  out += static_cast<char>(size);
  out += static_cast<char>(0);
  return out + fields;
}

class Modes : public archive::CpioHandler {
public:
  Action entry(const archive::CpioEntry &e) override {
    modes.push_back(e.mode);
    return SKIP_DATA;
  }

  std::vector<uint32_t> modes;
};

} // unnamed namespace

TEST("an Apple Archive record whose type and mode differ is refused") {
  const struct {
    char type;
    uint16_t mode;
    bool ok;
  } cases[] = {{'F', 0100644, true},  {'F', 0644, true},
               {'D', 040755, true},   {'L', 0120755, true},
               {'F', 040755, false},  {'D', 0100644, false},
               {'L', 0100644, false}, {'P', 040755, false}};

  for (const auto &test : cases) {
    ut::Context context(std::string(1, test.type) + " " +
                        std::to_string(test.mode));
    Modes modes;
    const std::unique_ptr<extract::EntryReader> reader =
        extract::makeAarEntryReader(modes, 0);
    reader->start(0);
    const std::string data = record(test.type, test.mode);
    std::string error;
    const bool ok = reader->feed(
        reinterpret_cast<const uint8_t *>(data.data()), data.size(), error);
    CHECK_EQ(ok, test.ok);
    CHECK_EQ(modes.modes.size(), test.ok ? 1u : 0u);
    CHECK_EQ(error,
             test.ok ? "" : "the type of a does not match its mode");
  }
}
