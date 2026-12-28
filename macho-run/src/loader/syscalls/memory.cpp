#include "core/machine.h"
#include <algorithm>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <unistd.h>
#include <vector>

// Mach VM calls return kern_return_t directly, unlike mmap.
enum KernelResult { Success = 0, NoSpace = 3, InvalidArgument = 4 };

namespace {
// <sys/mman.h> of Darwin.
enum MapFlag : uint64_t { MapShared = 0x1, MapPrivate = 0x2, MapFixed = 0x10, MapAnon = 0x1000 };
enum SyncFlag : uint64_t { MsAsync = 0x1, MsSync = 0x10, MsAll = 0x1f };
enum { DarwinPageout = 10, DarwinZero = 11 }; // madvise
enum { InheritNone = 2 };                                           // minherit: share 0, copy 1, none 2
// The errno values of Darwin that these calls return (the same numbers as on Linux).
enum Error {
  NotPermitted = 1, BadDescriptor = 9, NoMemory = 12, Access = 13, BadAddress = 14, NoDevice = 19, Invalid = 22,
  NotSupported = 45
};
// Removes [a, e) from MAP, whose ranges are keyed by their start and have an end. What a range has outside stays.
template <class T> void cutRanges(std::map<uint64_t, T>& map, uint64_t a, uint64_t e) {
  auto it = map.upper_bound(a);

  if (it != map.begin()) {
    --it;
  }

  while (it != map.end() && it->first < e) {
    const uint64_t s = it->first;
    T range = it->second;

    if (range.end <= a) {
      ++it;
      continue;
    }

    it = map.erase(it);

    if (e < range.end) {
      map.emplace(e, range);
    }

    if (s < a) {
      range.end = a;
      map.emplace(s, range);
    }
  }
}
} // namespace

// A MAP_SHARED mapping of a file overlaps [a, e); READ_ONLY_ONLY: one of a descriptor that was not open for
// writing.
bool Syscalls::fileMapped(uint64_t a, uint64_t e, bool readOnlyOnly) {
  auto it = fileMaps.upper_bound(a);

  if (it != fileMaps.begin()) {
    --it;
  }

  for (; it != fileMaps.end() && it->first < e; ++it) {
    if (it->second.end > a && (!readOnlyOnly || !it->second.writable)) {
      return true;
    }
  }

  return false;
}

void Syscalls::forgetFileMaps(uint64_t a, uint64_t e) {
  shmMaps.erase(shmMaps.lower_bound(a), shmMaps.lower_bound(e));
  shmIds.erase(shmIds.lower_bound(a), shmIds.lower_bound(e));
  machine.mem().forgetTails(a, e);
  cutRanges(fileMaps, a, e);
  cutRanges(privateMaps, a, e);
}

// munmap and vm_deallocate: the mappings of mmap and of vm_allocate in [a, e). What is not mapped is skipped.
void Syscalls::unmapRange(uint64_t a, uint64_t e) {
  Memory& m = machine.mem();
  uint64_t page = machine.arch().page;
  auto unmap = [&](uint64_t s, uint64_t n) {
    forgetFileMaps(s, s + n);
    m.unmap(s, n);
  };

  if (mapsReady) {
    lowMap.release(a, e, page, unmap);
    highMap.release(a, e, page, unmap);
  }

  releaseFar(a, e);
  releaseVm(a, e);
}

// The pages of vm_allocate in [a, e).
void Syscalls::releaseVm(uint64_t a, uint64_t e) {
  Memory& m = machine.mem();
  uint64_t page = machine.arch().page;

  // Runs of pages in one call: Unicorn splits its region at every call.
  for (auto it = vmPages.lower_bound(a / page); it != vmPages.end() && *it < e / page;) {
    uint64_t first = *it, next = first;

    while (it != vmPages.end() && *it == next && next < e / page) {
      it = vmPages.erase(it);
      next++;
    }

    if (sharing) {
      vmFloor = std::max(vmFloor, next);
    }

    m.unmap(first * page, (next - first) * page);
  }
}

void Syscalls::initMaps() {
  if (!mapsReady) {
    lowMap.init(HEAP_BASE, HEAP_LIMIT);
    highMap.init(HEAP64_BASE, deviceLayout ? DEVICE_VM_MAX : HEAP64_LIMIT);
    mapsReady = true;
  }
}

// mmap(addr, len, prot, flags, fd, off) with the flags of Darwin. Returns the address or -errno. LOW: below
// 4 GB (the thread stacks of 64-bit programs).
int64_t Syscalls::mmapCall(uint64_t addr, uint64_t len, int prot, int flags, int fd, uint64_t off, bool low) {
  Memory& m = machine.mem();
  uint64_t page = machine.arch().page, size = roundup(len, page);
  bool anon = flags & MapAnon, shared = flags & MapShared, fixed = flags & MapFixed;

  initMaps();

  // The checks of Darwin's mmap: libsyscall refuses a length of 0 and flags without MAP_SHARED or MAP_PRIVATE,
  // the kernel an unaligned offset or MAP_FIXED address.
  if (len == 0 || size < len || !(flags & (MapShared | MapPrivate)) || (fixed && addr % page) ||
      (!anon && off % page)) {
    return -Invalid;
  }

  // A 32-bit macho-run cannot hold it, and size_t would keep only the low 32 bits.
  if (size != (size_t)size) {
    return -NoMemory;
  }

  prot &= MEM_ALL;
  struct stat st;
  int mode = 0;

  if (!anon) {
    const bool known = childFile != NoChildFile || fd <= 2 || files.count(fd);
    fd = childFile != NoChildFile ? childFile : fd;

    if (fd < 0 || !known || (mode = fcntl(fd, F_GETFL)) < 0 || fstat(fd, &st) < 0) {
      return -BadDescriptor;
    }

    mode &= O_ACCMODE;

    if (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode) || S_ISDIR(st.st_mode)) {
      return -Invalid;
    }

    if (mode == O_WRONLY || (shared && (prot & MEM_W) && mode != O_RDWR)) {
      return -Access;
    }

    if (!S_ISREG(st.st_mode)) {
      return -NoDevice;
    }
  }

  AddrRanges* r = machine.arch().wide && !low ? &highMap : &lowMap;
  auto unmap = [&](uint64_t s, uint64_t n) {
    forgetFileMaps(s, s + n);
    m.unmap(s, n);
  };

  // The parts of a MAP_FIXED mapping inside the areas of mmap and outside them. The areas must know their part, or
  // a later mmap gets an address inside the mapping.
  auto parts = [&](auto inside, auto outside) {
    uint64_t a = addr, e = addr + size;

    for (AddrRanges* area : {&lowMap, &highMap}) {
      uint64_t s = std::max(a, area->begin()), t = std::min(e, area->end());

      if (s < t) {
        if (a < s) {
          outside(a, s);
        }

        inside(*area, s, t);
        a = t;
      }
    }

    if (a < e) {
      outside(a, e);
    }
  };

  if (fixed) {
    // Inside the areas of mmap, where the loader keeps nothing of its own, or where nothing is mapped (except
    // other such mappings and memory of vm_allocate).
    bool free = addr + size > addr;

    if (free) {
      parts([](AddrRanges&, uint64_t, uint64_t) {}, [&](uint64_t s, uint64_t t) { free = free && farFree(s, t); });
    }

    if (!free) {
      return -NoMemory;
    }

    parts([&](AddrRanges& area, uint64_t s, uint64_t t) { area.take(s, t, page, unmap); },
          [&](uint64_t s, uint64_t t) {
            releaseFar(s, t);
            releaseVm(s, t);
          });
  } else if (!r->alloc(size, page, &addr, anon && r == &highMap && size >= HugePage ? HugePage : page)) {
    return -NoMemory;
  }

  const uint64_t filebytes = !anon && (uint64_t)st.st_size > off ? std::min<uint64_t>(size, st.st_size - off) : 0;
  bool ok;

  if (!anon && shared) {
    ok = m.mapHostFile(addr, size, prot, fd, off, mode == O_RDWR);

    if (ok) {
      fileMaps[addr] = {addr + size, mode == O_RDWR};
    }
  } else if (!anon) {
    ok = mapPrivate(addr, size, prot, fd, off, filebytes, st, !fixed);
  } else {
    ok = (shared && m.mapShared(addr, size, prot)) || m.map(addr, size, prot);
  }

  if (ok && !anon && (prot & MEM_X)) {
    m.codeAdded(addr, filebytes);
  }

  if (ok && fixed) {
    parts([](AddrRanges&, uint64_t, uint64_t) {}, [&](uint64_t s, uint64_t t) { farMaps[s] = t; });
  }

  if (!ok) {
    if (fixed) {
      parts([&](AddrRanges& area, uint64_t s, uint64_t t) { area.release(s, t, page, [](uint64_t, uint64_t) {}); },
            [](uint64_t, uint64_t) {});
    } else {
      r->cancel(addr, size, page);
    }

    return anon || !shared ? -NoMemory : -NoDevice;
  }

  return (int64_t)addr;
}

// The program is about to cut the file ST to SIZE bytes.
void Syscalls::beforeCut(const struct stat& st, uint64_t size) {
  for (auto it = privateMaps.begin(); it != privateMaps.end();) {
    if (it->second.ino == st.st_ino && it->second.dev == st.st_dev && size < (uint64_t)st.st_size) {
      machine.mem().keepContents(it->first, it->second.end - it->first);
      it = privateMaps.erase(it);
    } else {
      ++it;
    }
  }
}

// The program is about to open the file ST for writing. Larger mappings follow the file, see mapPrivate.
void Syscalls::beforeWriting(const struct stat& st) {
  for (auto it = privateMaps.begin(); it != privateMaps.end();) {
    if (it->second.ino == st.st_ino && it->second.dev == st.st_dev && it->second.end - it->first <= KeptMax) {
      machine.mem().keepContents(it->first, it->second.end - it->first);
      it = privateMaps.erase(it);
    } else {
      ++it;
    }
  }
}

// Whether the program can write to the file ST now. With many descriptors, it does not look at them all.
bool Syscalls::mayWrite(const struct stat& st) const {
  const size_t LookMax = 100;

  if (files.size() > LookMax) {
    return true;
  }

  for (const auto& f : fileMaps) {
    if (f.second.writable) {
      return true;
    }
  }

  auto writes = [&](int fd) {
    struct stat other;
    int mode = fcntl(fd, F_GETFL);
    return mode >= 0 && (mode & O_ACCMODE) != O_RDONLY && fstat(fd, &other) == 0 && other.st_ino == st.st_ino &&
           other.st_dev == st.st_dev;
  };

  return writes(0) || writes(1) || writes(2) || std::any_of(files.begin(), files.end(), writes);
}

// pread for a copy of a file. UNLOCK: what is not in the page cache is read without the lock of the loader, so that the
// other threads do not wait for the disk.
ssize_t Syscalls::readForCopy(int fd, uint8_t* buf, size_t n, uint64_t off, bool unlock) {
#if defined(__linux__) && defined(RWF_NOWAIT)
  if (unlock) {
    iovec v = {buf, n};
    const ssize_t k = preadv2(fd, &v, 1, (off_t)off, RWF_NOWAIT);

    if (k == (ssize_t)n) {
      return k;
    }
  }
#endif
  auto call = [&] { return pread(fd, buf, n, (off_t)off); };
  return unlock ? machine.unlocked(call) : call();
}

// mmap(MAP_PRIVATE) of the file FD (ST) with FILEBYTES bytes from OFF on. RESERVED: no other thread gets the range.
bool Syscalls::mapPrivate(uint64_t addr, uint64_t size, int prot, int fd, uint64_t off, uint64_t filebytes,
                          const struct stat& st, bool reserved) {
  // On macOS, changes of the file after the mmap do not show. That needs a copy of the file. A small file gets it now,
  // one up to KeptMax when the program opens the file for writing. Copying them all at once would be slow for a
  // linker, which maps thousands of object files.
  const uint64_t CopyMax = 16 << 10;
  Memory& m = machine.mem();
  const bool follow = filebytes > KeptMax || (filebytes > CopyMax && !(prot & MEM_W) && !mayWrite(st));

  // Not for code: the file system may be mounted with noexec.
  if (follow && !(prot & MEM_X) && m.mapPrivateFile(addr, size, prot, fd, off)) {
    privateMaps[addr] = {addr + size, st.st_dev, st.st_ino};
    return true;
  }

  // The pages behind the end of the file fault until it grows.
  uint64_t copied = roundup(filebytes, machine.arch().page);
  const bool behind = copied < size && !(prot & MEM_X) &&
                      m.mapPrivateFile(addr + copied, size - copied, prot, fd, off + copied);

  if (!behind) {
    copied = size;
  }

  const uint64_t Chunk = 1 << 20;
  std::vector<uint8_t> buf((size_t)std::min(filebytes, Chunk));
  ssize_t k = readForCopy(fd, buf.data(), buf.size(), off, reserved);
  bool ok = !copied || m.mapCopy(addr, copied, prot, buf.data(), (size_t)std::max<ssize_t>(k, 0));

  for (uint64_t done = 0; ok && k > 0 && (done += (uint64_t)k) < filebytes;) {
    k = pread(fd, buf.data(), (size_t)std::min(filebytes - done, Chunk), (off_t)(off + done));
    ok = k <= 0 || m.write(addr + done, buf.data(), (size_t)k); // the file got shorter: zeros
  }

  if (!ok) {
    if (behind) {
      m.unmap(addr + copied, size - copied);
    }

    m.unmap(addr, copied);
  }

  return ok;
}

void Syscalls::memoryCall(uint64_t num, uint64_t r0, uint64_t r1, uint64_t r2) {
  Memory& m = machine.mem();
  uint64_t page = machine.arch().page;
  int ws = machine.arch().ws;
  uint64_t size = roundup(r1, page);
  // The range of munmap, mprotect, msync and madvise: an unaligned address is EINVAL, as in Darwin's kernel, with
  // the page size of the program (16 KB on arm64 and arm64_32).
  bool badRange = r0 % page || size < r1 || r0 + size < r0;

  switch (num) {
    case guest::Call::Mmap:      // the older runtimes: anonymous, -1 for an error
    case guest::Call::MmapLow: { // the same below 4 GB (64-bit guests: thread stacks)
      int64_t a = mmapCall(r0, r1, (int)r2, (int)(machine.reg(R_A3) | MapAnon), -1, 0, num == guest::Call::MmapLow);
      machine.setRet(a < 0 ? (uint64_t)-1 : (uint64_t)a);
      return;
    }

    case guest::Call::MmapBlock: { // mmap(block): addr, len, prot, flags, fd, offset as 64-bit words
      int64_t b[6];
      m.mustRead(r0, b, sizeof b);
      machine.setRet((uint64_t)mmapCall(b[0], b[1], (int)b[2], (int)b[3], (int)b[4], b[5], false));
      return;
    }

    case guest::Call::Munmap: // munmap(addr, len): what is not mapped is skipped
      if (badRange || size == 0) {
        machine.setRet(-Invalid);
        return;
      }

      unmapRange(r0, r0 + size);
      machine.setRet(0);
      return;

    case guest::Call::Mprotect: // mprotect(addr, len, prot): W^X is not enforced, as for a process without the
                                // hardened runtime
      if (badRange) {
        machine.setRet(-Invalid);
      } else if ((r2 & MEM_W) && fileMapped(r0, r0 + size, true)) {
        machine.setRet(-Access); // MAP_SHARED of a file that was opened read-only
      } else if (!size || m.protect(r0, size, (int)(r2 & MEM_ALL))) {
        if (size && (r2 & MEM_X)) {
          m.codeAdded(r0, size);
        }

        machine.setRet(0);
      } else {
        machine.setRet(-NoMemory);
      }

      return;

    case guest::Call::Msync: // msync(addr, len, flags): the host writes the pages of shared file mappings back
      if (badRange || (r2 & ~(uint64_t)MsAll) || (r2 & (MsAsync | MsSync)) == (MsAsync | MsSync)) {
        machine.setRet(-Invalid);
        return;
      }

      if (!m.covered(r0, size)) {
        machine.setRet(-NoMemory);
        return;
      }

      for (auto& f : fileMaps) {
        uint64_t a = std::max(f.first, r0), e = std::min(f.second.end, r0 + size);
        uint8_t* p = a < e ? m.hostPtr(a, e - a, false) : nullptr;

        if (p) { // the host wants the start of one of its pages, which can be larger than the guest's
          const uintptr_t head = (uintptr_t)p % (uintptr_t)sysconf(_SC_PAGESIZE);
          msync(p - head, e - a + head, r2 & MsAsync ? MS_ASYNC : MS_SYNC);
        }
      }

      machine.setRet(0);
      return;

    case guest::Call::Mincore: { // mincore(addr, len, vec): never fails on Darwin; pages that are not mapped read as 0x80
      uint64_t first = r0 - r0 % page;

      if (r1 == 0 || r0 + r1 < r0) {
        machine.setRet(0);
        return;
      }

      uint64_t pages = (roundup(r0 + r1, page) - first) / page;
      std::vector<uint8_t> vec(pages, 0x80);

      for (uint64_t i = 0; i < pages; i++) {
        uint64_t p = first + i * page;
#ifdef __OpenBSD__
        uint8_t* h = nullptr; // no mincore()
#else
        uint8_t* h = m.hostPtr(p, page, false);
#endif

        // Unicorn keeps the memory to itself: a page with a non-zero byte counts as resident.
        if (!h) {
          std::vector<uint8_t> pg(page);

          if (m.read(p, pg.data(), pg.size())) {
            for (uint8_t c : pg) {
              if (c) {
                vec[i] = fileMapped(p, p + page, false) ? 0x03 : 0x87;
                break;
              }
            }
          }
        }

#ifndef __OpenBSD__
        // The host pages that hold the page of the program. The page of the program is several host pages on arm64.
        if (h) {
          uintptr_t hp = (uintptr_t)sysconf(_SC_PAGESIZE);
          uintptr_t lo = (uintptr_t)h & ~(hp - 1), hi = ((uintptr_t)h + page + hp - 1) & ~(hp - 1);
          std::vector<unsigned char> res((hi - lo) / hp);
#ifdef __linux__
          unsigned char* rv = res.data();
#else
          char* rv = (char*)res.data();
#endif
          if (::mincore((void*)lo, hi - lo, rv) == 0) {
            bool resident = false;

            for (unsigned char c : res) {
              resident |= (c & 1) != 0;
            }

            if (resident) {
              vec[i] = fileMapped(p, p + page, false) ? 0x03 : 0x87;
            }
          }
        }
#endif
      }

      machine.setRet(m.store(r2, vec.data(), vec.size()) ? 0 : -BadAddress);
      return;
    }

    case guest::Call::Mlock:      // mlock, munlock(addr, len): the address is rounded down; nothing is locked
    case guest::Call::Munlock:
    case guest::Call::Minherit: { // minherit(addr, len, inherit): accepted, fork copies all memory
      uint64_t a = r0 - r0 % page, e = roundup(r0 + r1, page);

      if (e < a || (num == guest::Call::Minherit && r2 > InheritNone)) {
        machine.setRet(-Invalid);
      } else if (!m.covered(a, e - a)) {
        machine.setRet(num == guest::Call::Minherit ? -Invalid : -NoMemory);
      } else {
        machine.setRet(0);
      }

      return;
    }

    case guest::Call::Madvise: { // madvise(addr, len, advice) as on macOS 26: the pages keep their contents, also
                                 // for MADV_DONTNEED, MADV_FREE and MADV_FREE_REUSABLE; MADV_ZERO zeroes them. The
                                 // address is rounded down to a page.
      uint64_t a = r0 & ~(page - 1), e = roundup(r0 + r1, page);
      int advice = (int)r2;

      if (advice == DarwinPageout) {
        machine.setRet(-NotSupported);
      } else if (advice < 0 || advice > DarwinZero) {
        machine.setRet(-Invalid);
      } else if (r1 == 0) {
        machine.setRet(0);
      } else if (r0 + r1 < r0 || e < a || !m.covered(a, e - a)) {
        machine.setRet(-Invalid);
      } else if (advice != DarwinZero) {
        machine.setRet(0);
      } else if (fileMapped(a, e, false)) {
        machine.setRet(-NotPermitted);
      } else {
        machine.setRet(m.discard(a, e - a) ? 0 : -Invalid);
      }

      return;
    }

    case guest::Call::Discard: // mrun_discard(addr, len): the heap gives free pages back; they read zeros. The pages of
                               // a shared file mapping are skipped.
      if (badRange || !m.covered(r0, size)) {
        machine.setRet(-Invalid);
        return;
      }

      if (!fileMapped(r0, r0 + size, false)) {
        m.discard(r0, size);
      } else {
        for (uint64_t p = r0; p < r0 + size; p += page) {
          if (!fileMapped(p, p + page, false)) {
            m.discard(p, page);
          }
        }
      }

      machine.setRet(0);
      return;

    case guest::Call::VmQuery:
      sysVmQuery(r0, r1, r2);
      return;

    case guest::Call::CacheFlush: // sys_icache_invalidate(addr, len): code that the program wrote. With --native the
                                  // helper has flushed the instruction cache (flush_code in native-runner/helper.c).
      m.codeChanged(r0, r1);
      m.codeAdded(r0, r1);
      machine.setRet(0);
      return;

    case guest::Call::VmAllocate: { // vm_allocate(&addr, size): anywhere, the address is returned
                                    // in *addr
      const uint64_t length = roundup(size, page); // the whole pages, as on Darwin
      uint64_t pg = std::max(VM_BASE / page, vmFloor), n = length / page;

      if (pg + n > VM_LIMIT / page) {
        pg = VM_BASE / page;
      }

      while (pg + n <= VM_LIMIT / page) {
        uint64_t busy = 0;
        bool any = false;

        for (uint64_t p = pg; p < pg + n; p++) {
          if (vmPages.count(p) || inFar(p * page)) {
            busy = p;
            any = true;
          }
        }

        if (!any) {
          break;
        }

        pg = busy + 1;
      }

      uint64_t addr = pg * page;

      if (size == 0 || length < size || length != (size_t)length) {
        machine.setRet(NoSpace);
        return;
      } // KERN_NO_SPACE

      if (pg + n <= VM_LIMIT / page) {
        m.mmapOrDie(addr, length, MEM_R | MEM_W);

        for (uint64_t p = pg; p < pg + n; p++) {
          vmPages.insert(p);
        }
      } else { // the area of vm_allocate is small: what does not fit there goes where mmap puts its mappings
        initMaps();
        AddrRanges& area = machine.arch().wide ? highMap : lowMap;

        if (!area.alloc(length, page, &addr)) {
          machine.setRet(NoSpace);
          return;
        }

        if (!m.map(addr, length, MEM_R | MEM_W)) {
          area.cancel(addr, length, page);
          machine.setRet(NoSpace);
          return;
        }
      }

      m.writeWord(r0, addr, ws);
      machine.setRet(Success);
      return;
    }

    case guest::Call::VmDeallocate: // vm_deallocate(addr, size): also memory of mmap, as on Darwin; pages that are
                                    // not mapped are skipped
      unmapRange(r0 - r0 % page, roundup(r0 + r1, page));
      machine.setRet(Success);
      return;

    case guest::Call::VmRemap: { // vm_remap(block): block = target, size, src, flags; returns cur
                                 // and max after
                                 // them
      uint64_t target = m.readWord(r0, ws), size = m.readWord(r0 + ws, ws),
               src = m.readWord(r0 + 2 * ws, ws), flags = m.readWord(r0 + 3 * ws, ws);
      uint64_t lo = target / page, hi = roundup(target + size, page) / page;

      const uint64_t VM_FLAGS_OVERWRITE = 0x4000;
      bool overwrite = flags == VM_FLAGS_OVERWRITE;

      if ((flags && !overwrite) || target % page || src % page || size % page) {
        machine.setRet(InvalidArgument);
        return;
      } // KERN_INVALID_ARGUMENT: only a fixed address

      bool bad = false;
      // A target from vm_allocate that did not fit into its area: only to replace it.
      AddrRanges* area = nullptr;

      if (overwrite && mapsReady && lo < hi) {
        for (AddrRanges* r : {&lowMap, &highMap}) {
          if (r->contains(lo * page, hi * page) && r->covers(lo * page, hi * page)) {
            area = r;
          }
        }
      }

      for (uint64_t p = lo; p < hi && !area; p++) {
        if ((!overwrite && vmPages.count(p)) || p * page < VM_BASE || p * page >= VM_LIMIT) {
          bad = true;
        }
      }

      if (bad) {
        machine.setRet(NoSpace);
        return;
      } // KERN_NO_SPACE: without VM_FLAGS_OVERWRITE the target must be a free hole

      Bytes data = m.readBytes(src, size); // a copy: the emulator cannot share pages

      if (area) {
        area->take(lo * page, hi * page, page, [&](uint64_t s, uint64_t n) {
          forgetFileMaps(s, s + n);
          m.unmap(s, n);
        });
      } else if (overwrite) {
        unmapRange(lo * page, hi * page);
      }

      m.mmapOrDie(target, size, MEM_R | MEM_X);
      m.mustWrite(target, data.data(), data.size());

      for (uint64_t p = lo; p < hi && !area; p++) {
        vmPages.insert(p);
      }

      m.writeWord(r0 + 4 * ws, MEM_R | MEM_X, ws);
      m.writeWord(r0 + 5 * ws, MEM_ALL, ws);
      machine.setRet(Success);
      return;
    }
  }

  throw Fail(EXIT_BAD_SYSCALL, fmt("unknown system call %llu at %s", (unsigned long long)num,
                                   machine.where().c_str()));
}
