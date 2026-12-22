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

#include "common/formats/archive/known-archives.h"

#include <cstring>

#include "common/crypto/crypto.h"
#include "common/formats/archive/hashing-source.h"
#include "common/formats/archive/macbinary.h"

namespace archive {

namespace {

// Made by make-table.sh in the build directory: the array KnownArchives of
// KnownArchive, sorted by size, and KnownArchiveCount. An empty manifest gives
// one entry that is not counted.
#include "known-archives/known-archives.inc"

bool hasSource(const KnownArchive &entry, const char *name) {
  const size_t length = std::strlen(name);

  for (const char *p = entry.sources; *p;) {
    const char *end = std::strchr(p, ',');
    const size_t part = end ? static_cast<size_t>(end - p) : std::strlen(p);

    if (part == length && std::strncmp(p, name, length) == 0)
      return true;

    if (!end)
      break;

    p = end + 1;
  }

  return false;
}

std::string describe(const KnownArchive &entry, crypto::HashAlgorithm algorithm,
                     bool verdict) {
  std::string text = verdict ? "Known archive: ok (" : "Known archive (";
  text += entry.product;
  text += std::string(" ") + entry.version;

  if (entry.build[0] != '\0')
    text += std::string(", ") + entry.build;

  text += algorithm == crypto::SHA256 ? "; SHA-256 matches"
                                      : "; SHA-1 matches";
  text += hasSource(entry, "xcr") ? ", confirmed by xcodereleases"
                                  : ", confirmed by own checksums";
  return text + ")";
}

const KnownArchive *replacement = nullptr;
size_t replacementCount = 0;

} // unnamed namespace

const KnownArchive *getKnownArchives(size_t &count) {
  if (replacement) {
    count = replacementCount;
    return replacement;
  }

  count = KnownArchiveCount;
  return KnownArchives;
}

void setKnownArchivesForTesting(const KnownArchive *table, size_t count) {
  replacement = table;
  replacementCount = count;
}

KnownArchiveCheck checkKnownArchive(const Source &source,
                                    const KnownArchive *table, size_t count,
                                    bool verdict, std::string &text,
                                    std::string &error) {
  const uint64_t size = source.size();
  size_t low = 0, high = count;

  // The first entry that is not smaller than the size.
  while (low < high) {
    const size_t middle = low + (high - low) / 2;

    if (table[middle].size < size)
      low = middle + 1;
    else
      high = middle;
  }

  std::string sha256, sha1;
  bool haveSha256 = false, haveSha1 = false;

  for (size_t i = low; i < count && table[i].size == size; ++i) {
    const KnownArchive &entry = table[i];
    const crypto::HashAlgorithm algorithm =
        entry.sha256 ? crypto::SHA256 : crypto::SHA1;
    const char *expected = entry.sha256 ? entry.sha256 : entry.sha1;
    std::string &digest = entry.sha256 ? sha256 : sha1;
    bool &have = entry.sha256 ? haveSha256 : haveSha1;

    if (!expected)
      continue;

    if (!have) {
      HashingSource hashing(source, algorithm);

      if (!hashing.finish(digest, error))
        return KNOWN_ARCHIVE_FAILED;

      have = true;
    }

    if (digest == expected) {
      text = describe(entry, algorithm, verdict);
      return KNOWN_ARCHIVE_MATCH;
    }
  }

  return KNOWN_ARCHIVE_NO_MATCH;
}

KnownArchiveCheck checkKnownArchive(const Source &source, bool verdict,
                                    std::string &text, std::string &error) {
  size_t count;
  const KnownArchive *table = getKnownArchives(count);
  return checkKnownArchive(source, table, count, verdict, text, error);
}

KnownArchiveCheck checkKnownDiskImage(const Source &file,
                                      const KnownArchive *table, size_t count,
                                      bool verdict, std::string &text,
                                      std::string &error) {
  uint64_t offset, length;

  if (!findMacBinaryDataFork(file, offset, length))
    return checkKnownArchive(file, table, count, verdict, text, error);

  const SliceSource fork(file, offset, length);
  const KnownArchiveCheck result =
      checkKnownArchive(fork, table, count, verdict, text, error);

  if (result == KNOWN_ARCHIVE_MATCH)
    text.insert(text.size() - 1, "; data fork of a MacBinary file");

  return result;
}

KnownArchiveCheck checkKnownDiskImage(const Source &file, bool verdict,
                                      std::string &text, std::string &error) {
  size_t count;
  const KnownArchive *table = getKnownArchives(count);
  return checkKnownDiskImage(file, table, count, verdict, text, error);
}

} // namespace archive
