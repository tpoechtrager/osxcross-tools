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

#include "common/tests/harness/car-edit.h"

#include <algorithm>
#include <set>
#include <stdexcept>

#include "common/formats/archive/source.h"
#include "common/formats/compress/sink.h"
#include "common/formats/image/car-format.h"
#include "common/formats/image/car.h"

using namespace image;
using namespace image::car;

namespace harness {
namespace {

void appendLE32(util::Bytes &bytes, uint32_t number) {
  bytes.resize(bytes.size() + 4);
  util::writeLE32(&bytes[bytes.size() - 4], number);
}

void require(bool success, const std::string &error) {
  if (!success)
    throw std::runtime_error("car-edit: " + error);
}

std::vector<CarRecord> readRecords(const archive::BomStoreReader &store,
                                   uint32_t block) {
  archive::BomTree tree;
  std::string error;
  require(store.readTree(block, MaxFacetName, tree, error), error);
  std::vector<CarRecord> records;
  for (const archive::BomTreeEntry &entry : tree.entries) {
    CarRecord record;
    record.key = entry.key;
    require(store.readBlock(entry.value, record.value, error), error);
    records.push_back(std::move(record));
  }
  return records;
}

} // unnamed namespace

CarRenditionRecord::CarRenditionRecord(const util::Bytes &value)
    : header(value.begin(), value.begin() + RenditionHeaderSize) {
  size_t at = RenditionHeaderSize;
  const size_t end = at + util::readLE32(&value[168]);
  while (at < end) {
    const uint32_t tag = util::readLE32(&value[at]);
    const size_t start = at + 8;
    at = start + util::readLE32(&value[at + 4]);
    tlvs.push_back(std::make_pair(
        tag, util::Bytes(value.begin() + start, value.begin() + at)));
  }
  payload.assign(value.begin() + end, value.end());
}

util::Bytes &CarRenditionRecord::tlv(uint32_t tag) {
  for (auto &entry : tlvs)
    if (entry.first == tag)
      return entry.second;
  throw std::runtime_error("car-edit: there is no TLV " + std::to_string(tag));
}

void CarRenditionRecord::setSize(uint32_t width, uint32_t height) {
  util::Bytes &slices = tlv(TLV_SLICES), &metrics = tlv(TLV_METRICS);
  for (uint8_t *number : {&header[12], &slices[12], &metrics[20]}) {
    util::writeLE32(number, width);
    util::writeLE32(number + 4, height);
  }
}

util::Bytes CarRenditionRecord::join() const {
  util::Bytes value = header;
  for (const auto &entry : tlvs) {
    appendLE32(value, entry.first);
    appendLE32(value, static_cast<uint32_t>(entry.second.size()));
    util::append(value, entry.second);
  }
  util::writeLE32(&value[168],
                  static_cast<uint32_t>(value.size() - RenditionHeaderSize));
  util::writeLE32(&value[180], static_cast<uint32_t>(payload.size()));
  util::append(value, payload);
  return value;
}

CarEditor::CarEditor(const util::Bytes &file) {
  const archive::MemorySource source(file);
  archive::BomStoreReader store(source);
  std::string error;
  require(store.open(StoreLayout.alignment, error), error);
  for (const auto &variable : store.getVariables()) {
    if (variable.first == "APPEARANCEKEYS")
      appearances = readRecords(store, variable.second);
    else if (variable.first == "FACETKEYS")
      facets = readRecords(store, variable.second);
    else if (variable.first == "RENDITIONS")
      renditions = readRecords(store, variable.second);
    else if (variable.first != "BITMAPKEYS")
      require(
          store.readBlock(variable.second, variables[variable.first], error),
          error);
  }
  const util::Bytes &attributes = variables["KEYFORMAT"];
  for (size_t at = 12; at < attributes.size(); at += 4)
    format.push_back(util::readLE16(&attributes[at]));
}

CarRecord &CarEditor::find(const std::string &name, uint16_t part) {
  for (CarRecord &record : renditions)
    if (get(record, CAR_PART) == part &&
        std::equal(
            name.begin(), name.end(), record.value.begin() + 40,
            [](char a, uint8_t b) { return static_cast<uint8_t>(a) == b; }) &&
        !record.value[40 + name.size()])
      return record;
  throw std::runtime_error("car-edit: there is no rendition " + name);
}

size_t CarEditor::findAttribute(uint16_t attribute) const {
  const auto found = std::find(format.begin(), format.end(), attribute);
  require(found != format.end(),
          "there is no attribute " + std::to_string(attribute));
  return 2 * static_cast<size_t>(found - format.begin());
}

uint16_t CarEditor::get(const CarRecord &rendition, uint16_t attribute) const {
  return util::readLE16(&rendition.key[findAttribute(attribute)]);
}

void CarEditor::set(CarRecord &rendition, uint16_t attribute,
                    uint16_t value) const {
  util::writeLE16(&rendition.key[findAttribute(attribute)], value);
}

void CarEditor::swapIdentifiers(uint16_t a, uint16_t b) {
  const auto change = [&](uint8_t *number) {
    const uint16_t value = util::readLE16(number);
    util::writeLE16(number, value == a ? b : value == b ? a : value);
  };
  for (CarRecord &facet : facets)
    change(&facet.value[16]);
  for (CarRecord &rendition : renditions)
    change(&rendition.key[findAttribute(CAR_IDENTIFIER)]);
}

std::vector<CarRecord> CarEditor::makeMasks() const {
  std::vector<CarRecord> masks;
  const uint32_t count = static_cast<uint32_t>(format.size());
  for (const CarRecord &facet : facets) {
    const uint16_t identifier = util::readLE16(&facet.value[16]);
    CarRecord record;
    util::appendBE32(record.key, identifier);
    for (uint32_t number : {1u, 0u, 4 * (count + 1), count})
      appendLE32(record.value, number);
    for (uint16_t attribute : format) {
      std::set<uint16_t> values;
      for (const CarRecord &rendition : renditions)
        if (get(rendition, CAR_IDENTIFIER) == identifier)
          values.insert(get(rendition, attribute));
      uint32_t mask = 0;
      require(getMask(attribute, values, mask), "unknown mask");
      appendLE32(record.value, mask);
    }
    masks.push_back(std::move(record));
  }
  return masks;
}

util::Bytes CarEditor::write(const std::string &plain) {
  util::writeLE32(&variables["CARHEADER"][16],
                  static_cast<uint32_t>(renditions.size()));
  archive::BomStoreWriter store(StoreLayout);
  std::string error;
  for (const auto &variable : variables)
    require(
        store.addVariable(variable.first, store.add(variable.second), error),
        error);

  const auto addTree = [&](const char *name, std::vector<CarRecord> records,
                           archive::BomTreeLayout layout) {
    if (name == plain)
      layout.keys = archive::BOM_KEYS_IN_BLOCKS;
    std::sort(
        records.begin(), records.end(),
        [](const CarRecord &a, const CarRecord &b) { return a.key < b.key; });
    std::vector<archive::BomTreePair> pairs;
    for (const CarRecord &record : records) {
      archive::BomTreePair pair;
      pair.value = store.add(record.value);
      pair.key = layout.keys == archive::BOM_KEYS_INLINE
                     ? util::readBE32(&record.key[0])
                     : store.add(record.key);
      pairs.push_back(pair);
    }
    uint32_t head;
    require(store.addTree(layout, pairs, head, error) &&
                store.addVariable(name, head, error),
            error);
  };
  if (!appearances.empty())
    addTree("APPEARANCEKEYS", appearances, TreeLayout);
  addTree("FACETKEYS", facets, TreeLayout);
  addTree("RENDITIONS", renditions, TreeLayout);
  addTree("BITMAPKEYS", makeMasks(), MaskTreeLayout);
  compress::MemorySink sink;
  require(store.write(sink, error), error);
  return sink.bytes;
}

} // namespace harness
