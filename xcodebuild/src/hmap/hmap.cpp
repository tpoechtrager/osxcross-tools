/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#include "hmap/hmap.h"

#include <map>
#include <set>
#include <string>
#include <vector>

#include "common/util/bytes.h"

namespace hmap {
namespace {

// ('h' << 24) | ('m' << 16) | ('a' << 8) | 'p'
constexpr uint32_t Magic = 0x686d6170;
constexpr uint32_t SwappedMagic = 0x70616d68;
constexpr size_t HeaderSize = 24;
constexpr size_t BucketSize = 12;

char toLower(char c) {
  return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string lowerCase(const std::string &text) {
  std::string out = text;

  for (char &c : out)
    c = toLower(c);

  return out;
}

void appendLE16(std::string &out, uint16_t value) {
  out += static_cast<char>(value & 0xff);
  out += static_cast<char>(value >> 8);
}

void appendLE32(std::string &out, uint32_t value) {
  uint8_t bytes[4];
  util::writeLE32(bytes, value);
  out.append(reinterpret_cast<const char *>(bytes), 4);
}

// The string table: each string once, in the order of first use.
struct Strings {
  Strings() : data(1, '\0') {}

  std::string data;
  std::map<std::string, uint32_t> offsets;

  uint32_t add(const std::string &text) {
    auto it = offsets.find(text);

    if (it != offsets.end())
      return it->second;

    const uint32_t offset = static_cast<uint32_t>(data.size());
    data += text;
    data += '\0';
    offsets[text] = offset;
    return offset;
  }
};

// Puts the entry with the index into the bucket of its key's hash or, on
// a collision, into the next free one. The table holds index + 1, 0 for a
// free bucket.
void insertEntry(std::vector<size_t> &table,
                 const std::vector<const Entry *> &entries, size_t index) {
  const size_t mask = table.size() - 1;
  size_t bucket = hashKey(entries[index]->key) & mask;

  while (table[bucket] != 0)
    bucket = (bucket + 1) & mask;

  table[bucket] = index + 1;
}

// A header map whose header has been checked.
struct Reader {
  const std::string &data;
  bool swapped;
  uint32_t stringsOffset;
  uint32_t bucketCount;

  uint32_t read32(size_t offset) const {
    const uint8_t *p = reinterpret_cast<const uint8_t *>(data.data()) +
                       offset;
    return swapped ? util::readBE32(p) : util::readLE32(p);
  }

  // The string at an offset into the string table; false if it does not
  // end inside the data.
  bool getString(uint32_t offset, std::string &text) const {
    const size_t start = static_cast<size_t>(stringsOffset) + offset;

    if (start >= data.size())
      return false;

    const size_t end = data.find('\0', start);

    if (end == std::string::npos)
      return false;

    text = data.substr(start, end - start);
    return true;
  }
};

bool openReader(const std::string &data, Reader &reader,
                std::string &error) {
  if (data.size() < HeaderSize) {
    error = "too short for a header map";
    return false;
  }

  const uint8_t *p = reinterpret_cast<const uint8_t *>(data.data());
  const uint32_t magic = util::readLE32(p);

  if (magic != Magic && magic != SwappedMagic) {
    error = "not a header map";
    return false;
  }

  reader.swapped = magic == SwappedMagic;

  const uint16_t version =
      reader.swapped ? util::readBE16(p + 4) : util::readLE16(p + 4);

  if (version != 1) {
    error = "unknown header map version " + std::to_string(version);
    return false;
  }

  reader.stringsOffset = reader.read32(8);
  reader.bucketCount = reader.read32(16);

  if (reader.bucketCount == 0 ||
      (reader.bucketCount & (reader.bucketCount - 1)) != 0) {
    error = "the number of buckets is not a power of two";
    return false;
  }

  if (reader.bucketCount > (data.size() - HeaderSize) / BucketSize) {
    error = "the buckets do not fit into the file";
    return false;
  }

  if (reader.stringsOffset > data.size()) {
    error = "the string table is outside of the file";
    return false;
  }

  return true;
}

} // unnamed namespace

uint32_t hashKey(const std::string &key) {
  uint32_t hash = 0;

  for (char c : key)
    hash += static_cast<uint32_t>(static_cast<unsigned char>(toLower(c))) *
            13;

  return hash;
}

uint32_t getCountField(size_t entryCount, uint32_t bucketCount) {
  uint32_t extra = 0;

  for (uint32_t buckets = 16; buckets <= bucketCount; buckets *= 2)
    extra += (buckets + 5) / 6;

  return static_cast<uint32_t>(entryCount) + extra;
}

uint32_t getBucketCount(size_t entryCount) {
  uint32_t count = 8;

  while (3 * static_cast<uint64_t>(getCountField(entryCount, count)) >
         2 * static_cast<uint64_t>(count))
    count *= 2;

  return count;
}

std::string write(const std::vector<Entry> &entries) {
  std::vector<const Entry *> unique;
  std::set<std::string> keys;

  for (const Entry &entry : entries) {
    if (keys.insert(lowerCase(entry.key)).second)
      unique.push_back(&entry);
  }

  // Xcode fills a table of 8 buckets and doubles it whenever the next
  // entry would not fit (getBucketCount()), moving the entries over in the
  // order of the old buckets. Where colliding entries end up depends on
  // that order; this reproduces all 1010 maps of the measurements.
  std::vector<size_t> table(8, 0);

  for (size_t i = 0; i < unique.size(); ++i) {
    while (getBucketCount(i + 1) > table.size()) {
      std::vector<size_t> old(table.size() * 2, 0);
      old.swap(table);

      for (size_t index : old) {
        if (index != 0)
          insertEntry(table, unique, index - 1);
      }
    }

    insertEntry(table, unique, i);
  }

  const uint32_t bucketCount = static_cast<uint32_t>(table.size());
  std::vector<size_t> bucketOf(unique.size());

  for (size_t bucket = 0; bucket < table.size(); ++bucket) {
    if (table[bucket] != 0)
      bucketOf[table[bucket] - 1] = bucket;
  }

  // The strings are stored in the order in which the entries were added.
  std::vector<uint32_t> buckets(bucketCount * 3, 0);
  Strings strings;

  for (size_t i = 0; i < unique.size(); ++i) {
    const size_t bucket = bucketOf[i];
    buckets[bucket * 3] = strings.add(unique[i]->key);
    buckets[bucket * 3 + 1] = strings.add(unique[i]->prefix);
    buckets[bucket * 3 + 2] = strings.add(unique[i]->suffix);
  }

  std::string out;
  appendLE32(out, Magic);
  appendLE16(out, 1);
  appendLE16(out, 0);
  appendLE32(out, static_cast<uint32_t>(HeaderSize +
                                        bucketCount * BucketSize));
  appendLE32(out, getCountField(unique.size(), bucketCount));
  appendLE32(out, bucketCount);
  // Xcode leaves the longest value at 0; Clang does not need it.
  appendLE32(out, 0);

  for (uint32_t value : buckets)
    appendLE32(out, value);

  return out + strings.data;
}

bool read(const std::string &data, std::vector<Entry> &entries,
          std::string &error) {
  Reader reader = {data, false, 0, 0};
  entries.clear();

  if (!openReader(data, reader, error))
    return false;

  for (uint32_t i = 0; i < reader.bucketCount; ++i) {
    const size_t offset = HeaderSize + i * BucketSize;
    const uint32_t key = reader.read32(offset);

    if (key == 0)
      continue;

    Entry entry;

    if (!reader.getString(key, entry.key) ||
        !reader.getString(reader.read32(offset + 4), entry.prefix) ||
        !reader.getString(reader.read32(offset + 8), entry.suffix)) {
      error = "a string of bucket " + std::to_string(i) +
              " is outside of the file";
      entries.clear();
      return false;
    }

    entries.push_back(entry);
  }

  return true;
}

std::string lookup(const std::string &data, const std::string &key) {
  Reader reader = {data, false, 0, 0};
  std::string error;

  if (!openReader(data, reader, error))
    return std::string();

  const std::string wanted = lowerCase(key);
  uint32_t bucket = hashKey(key) & (reader.bucketCount - 1);

  for (uint32_t probes = 0; probes < reader.bucketCount; ++probes) {
    const size_t offset = HeaderSize + bucket * BucketSize;
    const uint32_t keyOffset = reader.read32(offset);
    std::string text;
    std::string prefix;
    std::string suffix;

    if (keyOffset == 0 || !reader.getString(keyOffset, text))
      return std::string();

    if (lowerCase(text) == wanted) {
      if (!reader.getString(reader.read32(offset + 4), prefix) ||
          !reader.getString(reader.read32(offset + 8), suffix))
        return std::string();

      return prefix + suffix;
    }

    bucket = (bucket + 1) & (reader.bucketCount - 1);
  }

  return std::string();
}

} // namespace hmap
