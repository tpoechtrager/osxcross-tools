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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_CAR_EDIT_H
#define OSXCROSS_COMMON_TESTS_HARNESS_CAR_EDIT_H

// Takes a compiled asset catalog apart, so that a test can change a record and
// write a file whose other parts still match.

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/formats/archive/bom-store.h"

namespace harness {

struct CarRecord {
  util::Bytes key;
  util::Bytes value;
};

// A rendition without its lengths.
struct CarRenditionRecord {
  explicit CarRenditionRecord(const util::Bytes &value);

  util::Bytes &tlv(uint32_t tag);
  // In the header and the TLVs of a bitmap with one slice.
  void setSize(uint32_t width, uint32_t height);
  util::Bytes join() const;

  util::Bytes header;
  std::vector<std::pair<uint32_t, util::Bytes>> tlvs;
  util::Bytes payload;
};

class CarEditor {
public:
  explicit CarEditor(const util::Bytes &file);

  // The first rendition with this name and part.
  CarRecord &find(const std::string &name, uint16_t part);
  uint16_t get(const CarRecord &rendition, uint16_t attribute) const;
  void set(CarRecord &rendition, uint16_t attribute, uint16_t value) const;
  // In the facets and the renditions.
  void swapIdentifiers(uint16_t a, uint16_t b);

  // Sorts the records and makes the number of the renditions and the masks
  // new. The tree 'plain' gets the head and the nodes of an installer Bom.
  util::Bytes write(const std::string &plain = "");

  std::map<std::string, util::Bytes> variables;
  std::vector<CarRecord> appearances, facets, renditions;

private:
  size_t findAttribute(uint16_t attribute) const;
  std::vector<CarRecord> makeMasks() const;

  std::vector<uint16_t> format;
};

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_CAR_EDIT_H
