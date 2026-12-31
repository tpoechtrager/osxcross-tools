/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#ifndef OSXCROSS_MACHO_RUN_CPU_DYNARMIC_CACHE_H
#define OSXCROSS_MACHO_RUN_CPU_DYNARMIC_CACHE_H

// The translations of the code of images (the program and its dylibs), kept in
// a file for the next run of the program. dynarmic has the format
// (SaveImageCache, LoadImageCache). This class decides where the file is,
// whether it fits, which code it may be used for and when it is written.

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <dynarmic/interface/A64/a64.h>

namespace dynarmic {

class TranslationCache {
public:
  // Null if DIRECTORY cannot be used: only the user may be able to write to it.
  // LIMIT: of the size of all files.
  static std::unique_ptr<TranslationCache> open(const std::string &directory,
                                                uint64_t limit);
  ~TranslationCache();
  TranslationCache(const TranslationCache &) = delete;
  TranslationCache &operator=(const TranslationCache &) = delete;

  // An image has its code in [LO, HI), with its final contents, which are at
  // MEMORY in this process.
  void imageLoaded(uint64_t lo, uint64_t hi, const uint8_t *memory);

  // Before the program runs, and before CODE has a translation: reads the file.
  // SETTINGS: what else changes the translations. SPACE: of CODE, in bytes.
  // PROGRAM: an address in the program, whose image names the file.
  void start(const std::shared_ptr<Dynarmic::A64::Jit::SharedCode> &code,
             uint64_t settings, uint64_t space, uint64_t program);

  // Something has changed the code in [ADDR, ADDR + SIZE), or there is new
  // code. From any thread.
  void codeChanged(uint64_t addr, uint64_t size);

  // The program ends or starts another one: writes the file if enough is new.
  void save();

  // This process is the child of a fork: what the parent has translated is not
  // new.
  void forked();

  // dynarmic has dropped all translations: the file stays as it is.
  void dropped();

private:
  struct Range {
    uint64_t lo, hi;
    uint64_t hash[2]; // of the contents
  };

  struct Image : Range {
    const uint8_t *memory;
  };

  struct Entry : Range { // of the file
    bool taken;          // its memory has other code now
    bool present;        // an image of the program
  };

  TranslationCache(int dir, uint64_t limit) : dir(dir), limit(limit) {}

  static Range rangeOf(uint64_t lo, uint64_t hi, const uint8_t *memory);
  void use(const Image &image);
  bool load();
  bool write(const std::vector<Range> &ranges);
  std::vector<std::pair<uint64_t, uint64_t>> keep(std::vector<Range> &ranges);
  void report(uint64_t grown, bool written) const;
  void clean();

  std::mutex mu; // codeChanged comes without the lock of the loader
  const int dir; // a descriptor of the directory
  const uint64_t limit;
  std::string name;
  uint8_t key[16] = {};
  // null before start and after dropped
  std::shared_ptr<Dynarmic::A64::Jit::SharedCode> code;
  std::vector<Image> images;
  std::vector<Entry> entries;
  uint64_t loaded = 0; // blocks of the file
  uint64_t usable = 0; // of them, those of images that the program has
  uint64_t before = 0; // new blocks that do not count (forked)
  uint64_t fileId = 0; // of the file that was there at the start, 0: none
};

} // namespace dynarmic

#endif // OSXCROSS_MACHO_RUN_CPU_DYNARMIC_CACHE_H
