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

// libFuzzer target for archive/known-archives (see fuzz.cpp for the others).
// The input is a mode byte and a file. Tables of known archives are made from
// the hashes of the file (and of its MacBinary data fork), and the lookups
// must find the file where they should and nowhere else. Crashes, hangs,
// sanitizer reports and wrong results are not fine.
//
// The bits of the mode: 0 SHA-1 instead of SHA-256 for the entry that is
// right, 1 an entry with a wrong hash and the same size in front of it, 2 an
// entry without a hash, 3 the verdict text, 4 the checksum of a MacBinary
// header is made right first.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/known-archives.h"
#include "common/formats/archive/macbinary.h"
#include "common/formats/archive/source.h"
#include "common/fuzz/macbinary-crc.h"

namespace {

// The strings of the entries of a table must stay valid while it is used.
struct Table {
  void add(uint64_t size, const std::string &hash, bool sha1, bool wrong) {
    hashes.push_back(hash);

    if (wrong)
      hashes.back()[0] = hashes.back()[0] == '0' ? '1' : '0';

    sizes.push_back(size);
    kinds.push_back(hash.empty() ? 0 : sha1 ? 1 : 2);
  }

  // The array, sorted by size as the lookup needs it.
  const archive::KnownArchive *build() {
    entries.clear();

    for (size_t i = 0; i < sizes.size(); ++i) {
      archive::KnownArchive entry = {sizes[i],
                                     kinds[i] == 2 ? hashes[i].c_str()
                                                   : nullptr,
                                     kinds[i] == 1 ? hashes[i].c_str()
                                                   : nullptr,
                                     "Xcode", "1.0", i % 2 ? "1A1" : "",
                                     i % 3 ? "own,xcr" : "own", "x.dmg"};
      size_t at = entries.size();

      while (at > 0 && entries[at - 1].size > entry.size)
        --at;

      entries.insert(entries.begin() + static_cast<std::ptrdiff_t>(at), entry);
    }

    return entries.data();
  }

  size_t count() const { return sizes.size(); }

  std::vector<std::string> hashes;
  std::vector<uint64_t> sizes;
  std::vector<int> kinds; // 0 none, 1 SHA-1, 2 SHA-256
  std::vector<archive::KnownArchive> entries;
};

std::string hexHash(crypto::HashAlgorithm algorithm, const uint8_t *data,
                    size_t size) {
  return util::toHex(crypto::hash(algorithm, data, size));
}

// A table with an entry for 'data', with the decoys that the mode asks for.
void fill(Table &table, uint8_t mode, const uint8_t *data, size_t size,
          bool wrong) {
  const bool sha1 = mode & 1;
  const std::string hash = hexHash(
      sha1 ? crypto::SHA1 : crypto::SHA256, data, size);

  if (mode & 2)
    table.add(size, hash, sha1, true);

  if (mode & 4)
    table.add(size, std::string(), false, false);

  table.add(size, hash, sha1, wrong);
}

void fail() { __builtin_trap(); }

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *input, size_t length) {
  if (length == 0)
    return 0;

  const uint8_t mode = input[0];
  const std::vector<uint8_t> file =
      (mode & 16) ? fuzz::withMacBinaryCrc(input + 1, length - 1)
                  : std::vector<uint8_t>(input + 1, input + length);
  const archive::MemorySource source(file);
  const bool verdict = (mode & 8) != 0;
  std::string text, error;
  const std::string prefix =
      verdict ? "Known archive: ok (" : "Known archive (";

  // The whole file: found with the right hash, not with a wrong one.
  Table whole, wrong;
  fill(whole, mode, file.data(), file.size(), false);
  fill(wrong, mode, file.data(), file.size(), true);

  if (archive::checkKnownArchive(source, whole.build(), whole.count(),
                                 verdict, text, error) !=
          archive::KNOWN_ARCHIVE_MATCH ||
      text.compare(0, prefix.size(), prefix) != 0 || text.back() != ')' ||
      archive::checkKnownArchive(source, wrong.build(), wrong.count(),
                                 verdict, text, error) !=
          archive::KNOWN_ARCHIVE_NO_MATCH)
    fail();

  Table other;
  other.add(file.size() + 1, hexHash(crypto::SHA256, file.data(), file.size()),
            false, false);
  other.add(0, std::string(), false, false);

  if (archive::checkKnownArchive(source, other.build(), other.count(),
                                 verdict, text, error) ==
      archive::KNOWN_ARCHIVE_MATCH)
    fail();

  // As a disk image: a MacBinary file is looked up by its data fork, never
  // as a whole; any other file as it is.
  uint64_t offset, forkLength;
  const bool macbinary =
      archive::findMacBinaryDataFork(source, offset, forkLength);
  const archive::KnownArchiveCheck wholeResult =
      archive::checkKnownDiskImage(source, whole.build(), whole.count(),
                                   verdict, text, error);

  if (wholeResult != (macbinary ? archive::KNOWN_ARCHIVE_NO_MATCH
                                 : archive::KNOWN_ARCHIVE_MATCH))
    fail();

  if (macbinary) {
    Table fork;
    fill(fork, mode, file.data() + offset, static_cast<size_t>(forkLength),
         false);
    const char suffix[] = "; data fork of a MacBinary file)";

    if (archive::checkKnownDiskImage(source, fork.build(), fork.count(),
                                     verdict, text, error) !=
            archive::KNOWN_ARCHIVE_MATCH ||
        text.size() < sizeof(suffix) - 1 ||
        text.compare(text.size() - (sizeof(suffix) - 1), sizeof(suffix) - 1,
                     suffix) != 0 ||
        archive::checkKnownArchive(source, fork.build(), fork.count(),
                                   verdict, text, error) ==
            archive::KNOWN_ARCHIVE_MATCH)
      fail();
  }

  // The table of the program: nothing is known about the result.
  archive::checkKnownArchive(source, verdict, text, error);
  archive::checkKnownDiskImage(source, verdict, text, error);

  // The replacement table is used by the lookups without a table until it is
  // taken away again.
  archive::setKnownArchivesForTesting(whole.build(), whole.count());

  if (archive::checkKnownArchive(source, verdict, text, error) !=
      archive::KNOWN_ARCHIVE_MATCH)
    fail();

  size_t count;

  if (archive::getKnownArchives(count) != whole.entries.data() ||
      count != whole.count())
    fail();

  archive::setKnownArchivesForTesting(nullptr, 0);
  return 0;
}
