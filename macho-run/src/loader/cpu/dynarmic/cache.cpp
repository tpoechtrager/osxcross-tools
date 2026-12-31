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

#include "cache.h"
#include "guest/arch.h"
#include "support/error.h"
#include "support/own-descriptors.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <elf.h>
#include <fcntl.h>
#include <link.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

namespace dynarmic {

using Dynarmic::A64::Jit;

namespace {

const char Magic[8] = {'m', 'r', 'u', 'n', 'j', 'i', 't', '1'};
const size_t DataAlign = 4096; // of the part that dynarmic writes

struct FileHeader {
  char magic[8];
  uint8_t key[16];
  uint64_t count;      // of the ranges that follow
  uint64_t rangesHash; // dynarmic has a hash of its part
};

struct FileRange {
  uint64_t lo, hi, hash[2];
};

// Not cryptographic: whoever could make a collision can also write to the
// files.
struct Hash {
  uint64_t a = 0x243f6a8885a308d3ull, b = 0x13198a2e03707344ull,
           c = 0xa4093822299f31d0ull, d = 0x082efa98ec4e6c89ull;

  static uint64_t mix(uint64_t x, uint64_t y) {
    const unsigned __int128 p = (unsigned __int128)x * y;
    return (uint64_t)p ^ (uint64_t)(p >> 64);
  }

  void block(const uint8_t *p) {
    uint64_t w[8];
    memcpy(w, p, sizeof w);
    a = mix(a ^ w[0], w[1] ^ 0x9e3779b97f4a7c15ull);
    b = mix(b ^ w[2], w[3] ^ 0xc2b2ae3d27d4eb4full);
    c = mix(c ^ w[4], w[5] ^ 0x165667b19e3779f9ull);
    d = mix(d ^ w[6], w[7] ^ 0xd6e8feb86659fd93ull);
  }

  void add(const void *data, size_t n) {
    const uint8_t *p = (const uint8_t *)data;
    uint8_t rest[64] = {};
    const uint64_t size = n;

    for (; n >= 64; n -= 64, p += 64)
      block(p);

    memcpy(rest, p, n);
    memcpy(rest + 56, &size, 8);

    if (n > 56) { // the size does not fit behind the data
      memcpy(rest, p, n);
      block(rest);
      memset(rest, 0, sizeof rest);
      memcpy(rest + 56, &size, 8);
    }

    block(rest);
  }

  void result(uint64_t out[2]) const {
    out[0] = mix(a ^ c, b ^ 0x9e3779b97f4a7c15ull) ^ d;
    out[1] = mix(b ^ d, c ^ 0xc2b2ae3d27d4eb4full) ^ a;
  }
};

// The build ID of the loader: the translations contain offsets of its
// functions. Empty if it has none.
std::string buildId() {
  std::string id;
  dl_iterate_phdr(
      [](dl_phdr_info *info, size_t, void *out) {
        for (int i = 0; i < info->dlpi_phnum; i++) {
          const ElfW(Phdr) &ph = info->dlpi_phdr[i];

          if (ph.p_type != PT_NOTE)
            continue;

          const uint8_t *p = (const uint8_t *)(info->dlpi_addr + ph.p_vaddr),
                        *end = p + ph.p_memsz;

          while (p + sizeof(ElfW(Nhdr)) <= end) {
            ElfW(Nhdr) n;
            memcpy(&n, p, sizeof n);
            const uint8_t *name = p + sizeof n,
                          *desc = name + ((n.n_namesz + 3) & ~3u);

            if (n.n_type == NT_GNU_BUILD_ID && n.n_namesz == 4 &&
                !memcmp(name, "GNU", 4)) {
              ((std::string *)out)->assign((const char *)desc, n.n_descsz);
            }

            p = desc + ((n.n_descsz + 3) & ~3u);
          }
        }

        return 1; // only the first object, which is the program
      },
      &id);
  return id;
}

// Whether only the user can write to the file or directory of FD.
bool trusted(int fd, bool directory, struct stat &st) {
  return fstat(fd, &st) == 0 && st.st_uid == geteuid() && !(st.st_mode & 022) &&
         (directory ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode));
}

// Of all files of one version of dynarmic.
std::string prefix() {
  return std::string(DYNARMIC_COMMIT).substr(0, 16) + "-";
}

uint64_t idOf(const struct stat &st) {
  return (uint64_t)st.st_ino ^ (uint64_t)st.st_dev << 48;
}

bool overlaps(uint64_t lo, uint64_t hi, uint64_t lo2, uint64_t hi2) {
  return lo < hi2 && lo2 < hi;
}

} // namespace

std::unique_ptr<TranslationCache>
TranslationCache::open(const std::string &path, uint64_t limit) {
  if (path.empty() || !limit || buildId().empty())
    return nullptr;

  LoaderFdLimit raised;
  int fd =
      ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);

  if (fd < 0 && errno == ENOENT) {
    for (size_t i = 1; (i = path.find('/', i)) != std::string::npos; i++)
      mkdir(path.substr(0, i).c_str(), 0700);

    mkdir(path.c_str(), 0700);
    fd = ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  }

  struct stat st;

  if (fd < 0 || !trusted(fd, true, st)) {
    if (fd >= 0)
      close(fd);

    return nullptr;
  }

  return std::unique_ptr<TranslationCache>(
      new TranslationCache(loaderFd(fd), limit));
}

TranslationCache::~TranslationCache() { close(dir); }

TranslationCache::Range TranslationCache::rangeOf(uint64_t lo, uint64_t hi,
                                                  const uint8_t *memory) {
  Range r = {lo, hi, {}};
  Hash h;
  h.add(memory, hi - lo);
  h.result(r.hash);
  return r;
}

void TranslationCache::imageLoaded(uint64_t lo, uint64_t hi,
                                   const uint8_t *memory) {
  Image image;
  static_cast<Range &>(image) = rangeOf(lo, hi, memory);
  image.memory = memory;

  std::lock_guard<std::mutex> l(mu);
  images.push_back(image);

  if (code)
    use(image);
}

// The caller holds mu.
void TranslationCache::use(const Image &image) {
  bool found = false;

  for (Entry &e : entries) {
    if (e.lo == image.lo && e.hi == image.hi &&
        !memcmp(e.hash, image.hash, sizeof e.hash)) {
      e.present = found = true;
      e.taken = false;
    } else if (overlaps(e.lo, e.hi, image.lo, image.hi)) {
      e.taken = true;
    }
  }

  if (found)
    usable += Jit::ActivateCachedRange(*code, image.lo, image.hi);
  else
    Jit::DiscardCachedRange(*code, image.lo, image.hi);
}

void TranslationCache::start(const std::shared_ptr<Jit::SharedCode> &c,
                             uint64_t settings, uint64_t space,
                             uint64_t program) {
  std::lock_guard<std::mutex> l(mu);

  if (images.empty())
    return;

  // The dylibs do not count here. They are compared one by one, so a new
  // version of one of them costs only its own translations.
  const Image *image = &images[0];

  for (const Image &i : images)
    if (program >= i.lo && program < i.hi)
      image = &i;

  Hash h;
  uint64_t out[2];
  const std::string id = buildId();
  const uint64_t numbers[] = {image->lo,           image->hi,
                              image->hash[0],      image->hash[1],
                              Jit::HostFeatures(), settings};
  h.add(DYNARMIC_COMMIT, strlen(DYNARMIC_COMMIT));
  h.add(id.data(), id.size());
  h.add(numbers, sizeof numbers);
  h.result(out);
  memcpy(key, out, sizeof key);

  code = c;
  name = prefix() + fmt("%016llx%016llx", (unsigned long long)out[0],
                        (unsigned long long)out[1]);

  if (!load()) {
    entries.clear();
  } else if (Jit::SpaceRemaining(*code) < space / 2) {
    // Every version of the file leaves gaps where code was that is not used any
    // more. Start again.
    Jit::ResetCode(*code);
    entries.clear();
    loaded = 0;
  }

  for (const Image &image : images)
    use(image);
}

bool TranslationCache::load() {
  LoaderFdLimit raised;
  const int fd = openat(dir, name.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
  struct stat st;

  if (fd < 0)
    return false;

  void *map = MAP_FAILED;
  const bool usable = trusted(fd, false, st);
  fileId = idOf(st);

  if (usable && (uint64_t)st.st_size > DataAlign) {
    map = mmap(nullptr, (size_t)st.st_size, PROT_READ,
               MAP_PRIVATE | MAP_POPULATE, fd, 0);
  }

  if (map == MAP_FAILED) {
    close(fd);
    return false;
  }

  const uint8_t *p = (const uint8_t *)map;
  const size_t size = (size_t)st.st_size;
  FileHeader header;
  memcpy(&header, p, sizeof header);
  size_t data = 0;

  if (!memcmp(header.magic, Magic, sizeof Magic) &&
      !memcmp(header.key, key, sizeof key) && header.count < 1 << 16 &&
      sizeof header + header.count * sizeof(FileRange) < size) {
    Hash h;
    uint64_t out[2];
    const FileRange *ranges = (const FileRange *)(p + sizeof header);
    h.add(ranges, header.count * sizeof *ranges);
    h.result(out);

    if (out[0] == header.rangesHash) {
      for (uint64_t i = 0; i < header.count; i++) {
        Entry e = {};
        e.lo = ranges[i].lo;
        e.hi = ranges[i].hi;
        memcpy(e.hash, ranges[i].hash, sizeof e.hash);
        entries.push_back(e);
      }

      data =
          roundup(sizeof header + header.count * sizeof(FileRange), DataAlign);
    }
  }

  // It checks the hash of its part before it uses any of it.
  loaded = data && data < size
               ? Jit::LoadImageCache(*code, p + data, size - data, key, 0)
               : 0;
  munmap(map, size);

  if (loaded) {
    if (time(nullptr) - st.st_mtime > 600) // for clean(): the file was used
      futimens(fd, nullptr);
  }

  close(fd);
  return loaded != 0;
}

void TranslationCache::codeChanged(uint64_t addr, uint64_t size) {
  std::lock_guard<std::mutex> l(mu);

  if (!code)
    return; // no image has its final contents yet

  // The blocks of the file that nobody has used stay: an image may be loaded
  // there next, with the same code.
  for (Entry &e : entries) {
    // as DynarmicCpu::codeChanged
    if (overlaps(e.lo, e.hi, addr < 4 ? 0 : addr - 4, addr + size + 4)) {
      e.taken = true;
      e.present = false;
    }
  }

  images.erase(std::remove_if(images.begin(), images.end(),
                              [&](const Image &i) {
                                return overlaps(i.lo, i.hi, addr, addr + size);
                              }),
               images.end());
}

void TranslationCache::forked() {
  std::lock_guard<std::mutex> l(mu);
  std::vector<Range> ranges;
  before = code ? Jit::ImageCacheGrowth(*code, keep(ranges)) : 0;
}

void TranslationCache::dropped() {
  std::lock_guard<std::mutex> l(mu);
  code = nullptr;
}

// What goes into the file: the images of the program, and the parts of the file
// that it did not need this time and whose memory has no other code. As pairs
// for dynarmic, in the order of the addresses.
std::vector<std::pair<uint64_t, uint64_t>>
TranslationCache::keep(std::vector<Range> &ranges) {
  ranges.assign(images.begin(), images.end());

  for (const Entry &e : entries)
    if (!e.taken && !e.present)
      ranges.push_back(e);

  std::sort(ranges.begin(), ranges.end(),
            [](const Range &a, const Range &b) { return a.lo < b.lo; });
  std::vector<std::pair<uint64_t, uint64_t>> pairs;

  for (const Range &r : ranges)
    pairs.push_back({r.lo, r.hi});

  return pairs;
}

void TranslationCache::save() {
  std::lock_guard<std::mutex> l(mu);

  if (!code)
    return;

  std::vector<Range> ranges;
  const uint64_t grown = Jit::ImageCacheGrowth(*code, keep(ranges));

  // Writing a file should save more time in the next runs than it takes.
  // MACHO_RUN_TEST_CODE_CACHE_NEW=<blocks>: for the tests only, writes also
  // what is not worth it.
  const char *test = getenv("MACHO_RUN_TEST_CODE_CACHE_NEW");

  if (grown <
      before + (test ? strtoul(test, nullptr, 10) : 100 + loaded / 32)) {
    report(grown, false);
    return;
  }

  // The memory of an image that nobody has written to is still that of its
  // file, which may have changed meanwhile.
  images.erase(std::remove_if(images.begin(), images.end(),
                              [](const Image &i) {
                                const Range now = rangeOf(i.lo, i.hi, i.memory);
                                return memcmp(now.hash, i.hash,
                                              sizeof now.hash) != 0;
                              }),
               images.end());

  keep(ranges);

  const bool written = !ranges.empty() && write(ranges);
  report(grown, written);
  before = written ? grown : before;
}

// MACHO_RUN_CODE_CACHE_STATS=1: for the tests, and to find out why a program
// starts slowly.
void TranslationCache::report(uint64_t grown, bool written) const {
  const char *on = getenv("MACHO_RUN_CODE_CACHE_STATS");

  if (on && !strcmp(on, "1")) {
    fprintf(stderr,
            "macho-run: translations: %llu in the file, %llu usable, %llu new, "
            "%s\n",
            (unsigned long long)loaded, (unsigned long long)usable,
            (unsigned long long)grown, written ? "written" : "not written");
  }
}

// Writes a new file and puts it in the place of the old one. A process that
// finds another one at it leaves the work to that one.
bool TranslationCache::write(const std::vector<Range> &ranges) {
  rlimit size;

  // A larger file than ulimit -f allows would end the process by SIGXFSZ.
  if (getrlimit(RLIMIT_FSIZE, &size) != 0 || size.rlim_cur != RLIM_INFINITY)
    return false;

  LoaderFdLimit raised;
  const int lock =
      openat(dir, "lock", O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);

  if (lock < 0)
    return false;

  const std::string temporary = name + fmt(".%d.tmp", (int)getpid());
  bool ok = false;
  int fd = -1;

  if (flock(lock, LOCK_EX | LOCK_NB) == 0) {
    unlinkat(dir, temporary.c_str(), 0);
    fd = openat(dir, temporary.c_str(),
                O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
  }

  if (FILE *f = fd >= 0 ? fdopen(fd, "w") : nullptr) {
    std::vector<FileRange> out;
    std::vector<std::pair<uint64_t, uint64_t>> pairs;

    for (const Range &r : ranges) {
      out.push_back({r.lo, r.hi, {r.hash[0], r.hash[1]}});
      pairs.push_back({r.lo, r.hi});
    }

    Hash h;
    uint64_t hash[2];
    h.add(out.data(), out.size() * sizeof out[0]);
    h.result(hash);

    FileHeader header = {};
    memcpy(header.magic, Magic, sizeof Magic);
    memcpy(header.key, key, sizeof key);
    header.count = out.size();
    header.rangesHash = hash[0];

    fwrite(&header, sizeof header, 1, f);
    fwrite(out.data(), sizeof out[0], out.size(), f);
    const size_t data =
        roundup(sizeof header + out.size() * sizeof out[0], DataAlign);

    ok = fseek(f, (long)data, SEEK_SET) == 0 &&
         Jit::SaveImageCache(*code, f, key, 0, pairs) != 0 && fflush(f) == 0 &&
         !ferror(f);

    struct stat mine, theirs;

    // Another process has written since this one looked for the file, and it
    // knows more.
    if (ok && fstat(fd, &mine) == 0 &&
        fstatat(dir, name.c_str(), &theirs, AT_SYMLINK_NOFOLLOW) == 0 &&
        idOf(theirs) != fileId && theirs.st_size >= mine.st_size) {
      ok = false;
    }

    ok = ok && renameat(dir, temporary.c_str(), dir, name.c_str()) == 0;
    fclose(f);

    if (!ok)
      unlinkat(dir, temporary.c_str(), 0);
    else
      clean();
  } else if (fd >= 0) {
    close(fd);
  }

  close(lock); // and with it, the lock is free
  return ok;
}

// Removes the files of other versions of dynarmic, what killed processes have
// left, and then the files that were not used for the longest time, until the
// rest fits into the limit. The caller has the lock.
void TranslationCache::clean() {
  struct File {
    std::string name;
    uint64_t size;
    time_t used;
  };

  std::vector<File> files;
  uint64_t total = 0;
  const int fd = openat(dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  DIR *d = fd >= 0 ? fdopendir(fd) : nullptr;

  if (!d) {
    if (fd >= 0)
      close(fd);

    return;
  }

  while (const dirent *e = readdir(d)) {
    const std::string n = e->d_name;
    const size_t dash = n.find('-');
    struct stat st;

    // Only names that this code makes: 16 digits of the commit, a dash and 32
    // digits of the key.
    if (dash != 16 || n.size() < 49 ||
        n.find_first_not_of("0123456789abcdef-") < 49 ||
        fstatat(dir, n.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0 ||
        !S_ISREG(st.st_mode)) {
      continue;
    }

    // of a process that was killed: this one has the lock
    const bool temporary = n.size() > 49;

    if (temporary || n.compare(0, 17, prefix()) != 0) {
      unlinkat(dir, n.c_str(), 0);
      continue;
    }

    files.push_back({n, (uint64_t)st.st_size, st.st_mtime});
    total += (uint64_t)st.st_size;
  }

  closedir(d);
  std::sort(files.begin(), files.end(),
            [](const File &a, const File &b) { return a.used < b.used; });

  for (const File &f : files) {
    if (total <= limit)
      break;

    unlinkat(dir, f.name.c_str(), 0);
    total -= f.size;
  }
}

} // namespace dynarmic
