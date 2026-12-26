#ifdef __linux__
#include "support/fds.h"
#include "native.h"
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/shm.h>

#ifdef MAP_POPULATE
#define POPULATE MAP_POPULATE
#else
#define POPULATE 0
#endif

namespace native {
NativeCpu::Backing::~Backing() {
  if (fd >= 0) {
    close(fd);
  }
}

NativeCpu::FileSizeLimit::FileSizeLimit() {
  if (getrlimit(RLIMIT_FSIZE, &old) == 0 && old.rlim_cur != old.rlim_max) {
    rlimit rl = {old.rlim_max, old.rlim_max};
    changed = setrlimit(RLIMIT_FSIZE, &rl) == 0;
  }
}

NativeCpu::FileSizeLimit::~FileSizeLimit() {
  if (changed) {
    int e = errno;
    setrlimit(RLIMIT_FSIZE, &old);
    errno = e;
  }
}

// A new memfd of at least SIZE bytes, and of WANTED bytes if the limit for files allows it.
std::shared_ptr<NativeCpu::Backing> NativeCpu::newBacking(uint64_t size, uint64_t wanted) {
  FileSizeLimit raised;
  auto b = std::make_shared<Backing>();
  b->size = std::max(size, std::min(std::max(size, wanted), (uint64_t)raised.old.rlim_max & ~(PAGE - 1)));

  if (b->size > raised.old.rlim_max) { // ftruncate would send SIGXFSZ
    return nullptr;
  }

  {
    LoaderFdLimit raisedFds;
    b->fd = loaderFd(memfd_create("macho-run-guest", MFD_CLOEXEC));
  }

  return b->fd >= 0 && ftruncate(b->fd, (off_t)b->size) == 0 ? b : nullptr;
}

// SIZE bytes of zeros for a mapping: part of a memfd that many mappings share, so that the loader can keep the
// descriptor (fork copies the memory through it).
bool NativeCpu::allocate(uint64_t size, std::shared_ptr<Backing>& mem, uint64_t& off) {
  if (size > ArenaSize / 4) {
    mem = newBacking(size, size);
    off = 0;
    return mem != nullptr;
  }

  if (!arena || size > arena->size - std::min(arena->used, arena->size)) {
    auto b = newBacking(size, ArenaSize);

    if (!b) {
      return false;
    }

    arena = b;
  }

  mem = arena;
  off = mem->used;
  mem->used += size + PAGE; // the gap keeps the kernel from merging neighbouring mappings, see region()
  return true;
}

static int dupHigh(int fd) {
  LoaderFdLimit raised;
  return fcntl(fd, F_DUPFD_CLOEXEC, fdBase());
}

uint64_t NativeCpu::lowestAddress() const {
  return hostLowestAddress();
}

uint64_t NativeCpu::highestAddress() const {
  return area.hi <= (1ull << 32) ? area.lo : ~0ull;
}

bool NativeCpu::map(uint64_t addr, uint64_t size, int prot) {
  return mapInit(addr, size, prot, nullptr, 0);
}

bool NativeCpu::isShared(uint64_t addr) const {
  auto it = regions.upper_bound(addr);

  if (it == regions.begin()) {
    return false;
  }

  const Region& r = std::prev(it)->second;
  return addr < r.end && (r.shared || r.file || (!r.mem && r.local));
}

bool NativeCpu::mapShared(uint64_t addr, uint64_t size, int prot) {
  return mapInit(addr, size, prot, nullptr, 0, true);
}

// map, with INITLEN bytes at INIT as the contents. The kernel copies them into the pages of the memfd (pwrite) and
// the mmap maps the pages that exist in one call. Writing through the mapping takes a page fault for every page.
bool NativeCpu::mapInit(uint64_t addr, uint64_t size, int prot, const uint8_t* init, uint64_t initlen,
                        bool shared) {
  uint64_t end = addr + size;

  if (addr % PAGE || size % PAGE || size == 0 || end < addr || end > (1ull << 47)) {
    return false;
  }

  if (addr < area.hi && end > area.lo) {
    return false;
  }

  auto it = regions.lower_bound(addr);
  if (it != regions.end() && it->first < end) {
    return false;
  }

  if (it != regions.begin() && std::prev(it)->second.end > addr) {
    return false;
  }

  if (!initlen && reserves(size, prot, shared)) {
    return reserve(addr, size);
  }

  std::shared_ptr<Backing> mem;
  uint64_t off = 0;

  if (shared ? !(mem = newBacking(size, size)) : !allocate(size, mem, off)) {
    return false;
  }

  bool ok = true;

  if (initlen) {
    FileSizeLimit raised;

    for (uint64_t done = 0; ok && done < initlen;) {
      ssize_t k = pwrite(mem->fd, init + done, initlen - done, (off_t)(off + done));

      ok = k > 0;
      done += ok ? (uint64_t)k : 0;
    }
  }

  void* p = MAP_FAILED;

  if (ok) {
    p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED | (initlen ? POPULATE : 0), mem->fd, (off_t)off);
  }

  if (p == MAP_FAILED) {
    return false;
  }

  Region r;
  r.start = addr;
  r.end = end;
  r.prot = prot;
  r.local = (uint8_t*)p;
  r.mem = mem;
  r.off = off;
  r.shared = shared;
  regions[addr] = r;
  if (initlen && (prot & MEM_X)) {
    flush((uint8_t*)p, initlen);
  }

  pushMap(r);
  return true;
}

bool NativeCpu::reserve(uint64_t addr, uint64_t size) {
  auto mem = newBacking(PAGE, PAGE); // nothing reads or writes it: the mapping has no access

  if (!mem) {
    return false;
  }

  Region r;
  r.start = addr;
  r.end = addr + size;
  regions[addr] = r;
  ops.push_back({MappingOp::MapShared, addr, size, 0, mem->fd, false, mem, false});
  return true;
}

// Memory for the pages of ADDR..ADDR+SIZE that are only reserved.
bool NativeCpu::commit(uint64_t addr, uint64_t size) {
  const uint64_t a = addr & ~(PAGE - 1), e = (addr + size + PAGE - 1) & ~(PAGE - 1);

  while (size) {
    auto it = regions.upper_bound(a);

    if (it != regions.begin()) {
      --it;
    }

    while (it != regions.end() && (it->second.local || it->second.end <= a)) {
      ++it;
    }

    if (it == regions.end() || it->first >= e) {
      return true;
    }

    const uint64_t s = std::max(it->first, a);
    split(s);
    split(e);
    Region r = regions[s];
    const uint64_t n = r.end - r.start;

    if (!allocate(n, r.mem, r.off)) {
      return false;
    }

    void* p = mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_SHARED, r.mem->fd, (off_t)r.off);

    if (p == MAP_FAILED) {
      return false;
    }

    r.local = (uint8_t*)p;
    regions[s] = r;
    pushMap(r);
  }

  return true;
}

bool NativeCpu::protect(uint64_t addr, uint64_t size, int prot) {
  if (!covered(addr, size) || (prot && !commit(addr, size))) {
    return false;
  }

  if (prot & MEM_W) {
    promote(addr, size); // a page that the program can write must be seen by this process too
  }

  split(addr);
  split(addr + size);

  for (auto it = regions.find(addr); it != regions.end() && it->first < addr + size; ++it) {
    it->second.prot = prot;

    if (prot & MEM_X) {
      flush(it->second.local, it->second.end - it->second.start);
    }
  }

  ops.push_back({MappingOp::Protect, addr, size, (uint64_t)prot, -1, false, nullptr, false});
  return true;
}

bool NativeCpu::unmap(uint64_t addr, uint64_t size) {
  if (size == 0) {
    return true;
  }

  uint64_t end = addr + size;
  split(addr);
  split(end);
  forgetFileback(addr, end);
  forgetStubs(addr, end);

  for (auto it = regions.lower_bound(addr); it != regions.end() && it->first < end;) {
    release(it->second);
    it = regions.erase(it);
  }

  ops.push_back({MappingOp::Unmap, addr, size, 0, -1, false, nullptr, false});
  return true;
}

bool NativeCpu::mapFile(uint64_t addr, uint64_t size, int prot, const Bytes& d, uint64_t off,
                        uint64_t filesize, bool guest_writes) {
  uint64_t fp = filesize & ~(PAGE - 1);

  if (guest_writes && filesize) {
    return mapInit(addr, size, prot, d.data() + off, filesize);
  }

  if (guest_writes || !fp || size % PAGE || addr % PAGE || (d.fileOff() + off) % PAGE) {
    return Memory::mapFile(addr, size, prot, d, off, filesize, guest_writes);
  }

  uint64_t end = addr + size;
  if (addr < area.hi && end > area.lo) {
    return false;
  }

  auto it = regions.lower_bound(addr);
  if (it != regions.end() && it->first < end) {
    return false;
  }

  if (it != regions.begin() && std::prev(it)->second.end > addr) {
    return false;
  }

  uint8_t* p = hostBlock(d, off, fp, size); // only the whole pages of the file
  int ffd = p ? dupHigh(d.fd())
              : -1; // our own: the image may be gone before the helper runs
  if (ffd < 0) {
    if (p) {
      munmap(p, size);
    }

    p = nullptr;
  }

  if (!p) {
    return Memory::mapFile(addr, size, prot, d, off, filesize, guest_writes);
  }

  Region r;
  r.start = addr;
  r.end = addr + fp;
  r.prot = prot;
  r.local = p;

  Region rest; // the partial page and the zeros: a memfd

  if (size > fp) {
    rest.start = addr + fp;
    rest.end = end;
    rest.prot = prot;
    rest.local = p + fp;

    if (!allocate(size - fp, rest.mem, rest.off) || !mapLocal(rest)) {
      close(ffd);
      munmap(p, size);
      return false;
    }

    memcpy(p + fp, d.data() + off + fp, filesize - fp);
  }

  regions[addr] = r;
  ops.push_back({MappingOp::MapPrivate, addr, fp, (uint64_t)prot | (d.fileOff() + off) / PAGE << 8, ffd, true, nullptr, false});

  if (size > fp) {
    regions[rest.start] = rest;
    pushMap(rest);
  }

  fileback[addr] = addr + fp;
  return true;
}

bool NativeCpu::discard(uint64_t addr, uint64_t size) {
  if (!covered(addr, size)) {
    return false;
  }

  promote(addr, size); // a page that is still the file of the program is copied first, then freed like the others

  // The mapping of this process and the one of the helper share the pages of one memfd: freeing them here
  // makes both read zeros.
  for (uint64_t a = addr, end = addr + size; a < end;) {
    Region* r = find(a);
    uint64_t k = std::min(end, r->end) - a;

    if (r->file || !r->local) { // the pages are the file's, or there are none
      a += k;
      continue;
    }

    if (madvise(r->local + (a - r->start), k, MADV_REMOVE) != 0) {
      memset(r->local + (a - r->start), 0, k);
    }

    a += k;
  }

  return true;
}

bool NativeCpu::mapHostFile(uint64_t addr, uint64_t size, int prot, int fd, uint64_t off, uint64_t filebytes,
                            bool writable) {
  return mapBacked(addr, size, prot, fd, off, filebytes, writable, false);
}

bool NativeCpu::mapShm(uint64_t addr, uint64_t size, int prot, int shmid, uint64_t shmbytes, bool readOnly) {
  return mapBacked(addr, size, prot, shmid, 0, shmbytes, !readOnly, true);
}

// FD: the file, or with SHM the id of a System V segment.
bool NativeCpu::mapBacked(uint64_t addr, uint64_t size, int prot, int fd, uint64_t off, uint64_t filebytes,
                          bool writable, bool shm) {
  uint64_t end = addr + size, fb = std::min(size, (filebytes + PAGE - 1) & ~(PAGE - 1));

  if (addr % PAGE || size % PAGE || size == 0 || off % PAGE || end < addr || end > (1ull << 47)) {
    return false;
  }

  if (addr < area.hi && end > area.lo) {
    return false;
  }

  auto it = regions.lower_bound(addr);
  if (it != regions.end() && it->first < end) {
    return false;
  }

  if (it != regions.begin() && std::prev(it)->second.end > addr) {
    return false;
  }

  void* m = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (m == MAP_FAILED) {
    return false;
  }

  // This process maps a file that is not open for writing privately: the program cannot write it, and a write of
  // the loader (a system call that fills a buffer) must not fault here. The helper maps it shared, read-only.
  uint8_t* p = (uint8_t*)m;
  // The helper gets the program's own descriptor. A duplicate of ours would have to be closed again, which drops the
  // fcntl locks of the process on the file. The program cannot close FD before the operation is sent, at the end of
  // this call, because the loader lock is held until then.
  int ffd = fb && !shm ? fd : -1;
  Region rest; // the pages after the end of the file: a memfd
  bool ok;

  if (shm) { // attached writable here when permitted, so that a system call that fills a buffer cannot fault
    ok = shmat(fd, p, SHM_REMAP) == p || (!writable && shmat(fd, p, SHM_REMAP | SHM_RDONLY) == p);
  } else {
    ok = !fb || (ffd >= 0 && mmap(p, fb, PROT_READ | PROT_WRITE, (writable ? MAP_SHARED : MAP_PRIVATE) | MAP_FIXED,
                                  fd, (off_t)off) != MAP_FAILED);
  }

  if (ok && size > fb) {
    rest.start = addr + fb;
    rest.end = end;
    rest.prot = prot;
    rest.local = p + fb;
    ok = allocate(size - fb, rest.mem, rest.off) && mapLocal(rest);
  }

  if (!ok) {
    munmap(p, size);
    return false;
  }

  if (fb) {
    Region r;
    r.start = addr;
    r.end = addr + fb;
    r.prot = prot;
    r.local = p;
    r.file = true;
    regions[addr] = r;
    if (shm) {
      ops.push_back({MappingOp::MapShm, addr, fb, (uint64_t)prot | (uint64_t)fd << 8, -1, false, nullptr, false});
    } else {
      ops.push_back({MappingOp::MapShared, addr, fb, (uint64_t)prot | off / PAGE << 8, ffd, false, nullptr, false});
    }
  }

  if (size > fb) {
    regions[addr + fb] = rest;
    pushMap(rest);
  }

  return true;
}

uint8_t* NativeCpu::hostPtr(uint64_t addr, size_t n, bool write) {
  Region* r = find(addr);

  if (!r || !r->local || addr + n < addr) {
    return nullptr;
  }

  uint8_t* p = r->local + (addr - r->start);

  while (addr + n > r->end) { // the pieces of one mapping are neighbours here too
    Region* next = find(r->end);

    if (!next || next->local != r->local + (r->end - r->start)) {
      return nullptr;
    }

    r = next;
  }

  if (write) {
    promote(addr, n);
  }

  return p;
}

bool NativeCpu::read(uint64_t addr, void* buf, size_t n) {
  if (!covered(addr, n)) {
    return false;
  }

  uint8_t* out = (uint8_t*)buf;

  while (n) {
    Region* r = find(addr);
    size_t k = (size_t)std::min<uint64_t>(n, r->end - addr);

    if (r->local) {
      memcpy(out, r->local + (addr - r->start), k);
    } else {
      memset(out, 0, k);
    }

    out += k;
    addr += k;
    n -= k;
  }

  return true;
}

bool NativeCpu::write(uint64_t addr, const void* buf, size_t n) {
  if (!covered(addr, n) || !commit(addr, n)) {
    return false;
  }

  promote(addr, n);
  const uint8_t* in = (const uint8_t*)buf;

  while (n) {
    Region* r = find(addr);
    size_t k = (size_t)std::min<uint64_t>(n, r->end - addr);
    uint8_t* p = r->local + (addr - r->start);
    memcpy(p, in, k);

    if (r->prot & MEM_X) {
      flush(p, k);
    }

    in += k;
    addr += k;
    n -= k;
  }

  return true;
}

// The mappings of the helper process, which hold those of the program, as the kernel lists them. Before the helper
// runs: those of the program and the area of the helper. What is not the program's (the helper, its stack, the vdso
// and vvar pages, some of which fault when read) has no access for the program.
bool NativeCpu::region(uint64_t addr, uint64_t* start, uint64_t* end, int* prot) {
  const bool found = hostRegion(addr, start, end, prot);
  auto it = stubAreas.upper_bound(addr);

  if (it != stubAreas.begin() && std::prev(it)->second > addr) {
    --it;
  }

  // The helper may not have mapped the area yet.
  if (it != stubAreas.end() && (!found || it->first < *start)) {
    *start = it->first;
    *end = it->second;
    *prot = 0;
    return true;
  }

  return found;
}

bool NativeCpu::hostRegion(uint64_t addr, uint64_t* start, uint64_t* end, int* prot) {
  FILE* f = pid > 0 ? fopen(fmt("/proc/%d/maps", (int)pid).c_str(), "re") : nullptr;

  if (f) {
    char line[512];
    bool found = false;

    while (!found && fgets(line, sizeof line, f)) {
      unsigned long long s, e;
      char p[5];

      if (sscanf(line, "%llx-%llx %4s", &s, &e, p) == 3 && e > addr) {
        *start = s;
        *end = e;
        *prot = !find(s) ? 0 : (p[0] == 'r' ? MEM_R : 0) | (p[1] == 'w' ? MEM_W : 0) | (p[2] == 'x' ? MEM_X : 0);
        found = true;
      }
    }

    fclose(f);
    return found;
  }

  auto it = regions.upper_bound(addr);

  if (it != regions.begin() && std::prev(it)->second.end > addr) {
    --it;
  }

  bool helperFirst = area.hi > addr && (it == regions.end() || area.lo < it->first);

  if (helperFirst) {
    *start = area.lo;
    *end = area.hi;
    *prot = 0;
  } else if (it != regions.end()) {
    *start = it->first;
    *end = it->second.end;
    *prot = it->second.prot;
  }

  return helperFirst || it != regions.end();
}

// The kernel maps the vdso and its data at a random address of the area of mmap, which is 16 TB wide on x86_64.
// ThreadSanitizer maps most of that area at fixed addresses. The helper makes its system calls itself and has its own
// return from signal handlers. The kernel can only remove such a mapping as a whole.
bool NativeCpu::vacate(uint64_t start, uint64_t end) {
  auto it = regions.lower_bound(start);

  if (it != regions.end() && it->first < end) {
    return true; // removed already, but the helper has not done it yet
  }

  LoaderFdLimit raised;
  FILE* f = pid > 0 ? fopen(fmt("/proc/%d/maps", (int)pid).c_str(), "re") : nullptr;
  char line[512];
  bool found = false;

  while (f && !found && fgets(line, sizeof line, f)) {
    unsigned long long s, e;
    found = sscanf(line, "%llx-%llx", &s, &e) == 2 && s == start && e == end &&
            (strstr(line, "[vdso]") || strstr(line, "[vvar"));
  }

  if (f) {
    fclose(f);
  }

  if (found) {
    ops.push_back({MappingOp::Unmap, start, end - start, 0, -1, false, nullptr, false});
  }

  return found;
}

NativeCpu::Region* NativeCpu::find(uint64_t addr) {
  auto it = regions.upper_bound(addr);

  if (it == regions.begin()) {
    return nullptr;
  }

  --it;
  return addr < it->second.end ? &it->second : nullptr;
}

bool NativeCpu::covered(uint64_t addr, uint64_t size) {
  uint64_t end = addr + size;

  if (end < addr) {
    return false;
  }
  while (addr < end) {
    Region* r = find(addr);

    if (!r) {
      return false;
    }

    addr = r->end;
  }

  return true;
}

void NativeCpu::split(uint64_t at) {
  Region* r = find(at);

  if (r && r->start < at) {
    Region n = *r;
    n.start = at;
    n.local = r->local ? r->local + (at - r->start) : nullptr;
    n.off = r->off + (at - r->start);
    r->end = at;
    regions[at] = n;
  }
}

void NativeCpu::release(Region& r) {
  uint64_t n = r.end - r.start;

  if (!r.local) {
    return;
  }

  if (r.mem && !r.shared) {
    madvise(r.local, n, MADV_REMOVE); // the memfd stays: free the pages
  }

  munmap(r.local, n);
}

// The local mapping of R at R.local, in place of what is there.
bool NativeCpu::mapLocal(const Region& r) {
  return mmap(r.local, r.end - r.start, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, r.mem->fd, (off_t)r.off) !=
         MAP_FAILED;
}

// The helper maps the memory of R.
void NativeCpu::pushMap(const Region& r) {
  ops.push_back({MappingOp::MapShared, r.start, r.end - r.start, (uint64_t)r.prot | r.off / PAGE << 8, r.mem->fd, false,
                 r.mem, r.shared});
}

void NativeCpu::forgetFileback(uint64_t a, uint64_t e) {
  std::vector<std::pair<uint64_t, uint64_t>> hit;
  auto it = fileback.upper_bound(a);

  if (it != fileback.begin()) {
    --it;
  }

  for (; it != fileback.end() && it->first < e;) {
    if (it->second > a) {
      hit.push_back(*it);
      it = fileback.erase(it);
    } else {
      ++it;
    }
  }

  for (auto& h : hit) {
    if (h.first < a) {
      fileback[h.first] = a;
    }

    if (h.second > e) {
      fileback[e] = h.second;
    }
  }
}

void NativeCpu::promote(uint64_t addr, uint64_t n) {
  if (fileback.empty() || !n) {
    return;
  }

  uint64_t a = addr & ~(PAGE - 1), e = (addr + n + PAGE - 1) & ~(PAGE - 1);
  std::vector<std::pair<uint64_t, uint64_t>> hits;
  auto it = fileback.upper_bound(a);

  if (it != fileback.begin()) {
    --it;
  }

  for (; it != fileback.end() && it->first < e; ++it) {
    if (it->second > a) {
      hits.push_back({std::max(it->first, a), std::min(it->second, e)});
    }
  }

  for (auto& h : hits) {
    forgetFileback(h.first, h.second);
    split(h.first);
    split(h.second);

    for (auto rt = regions.find(h.first); rt != regions.end() && rt->first < h.second; ++rt) {
      Region& r = rt->second;
      uint64_t k = r.end - r.start;
      void* t = MAP_FAILED;

      if (allocate(k, r.mem, r.off)) {
        t = mmap(nullptr, k, PROT_READ | PROT_WRITE, MAP_SHARED, r.mem->fd, (off_t)r.off);
      }

      if (t == MAP_FAILED) {
        throw Fail(EXIT_INTERNAL, "cannot copy a file page of the program");
      }

      memcpy(t, r.local, k);
      munmap(t, k);

      if (!mapLocal(r)) {
        throw Fail(EXIT_INTERNAL, "cannot copy a file page of the program");
      }

      pushMap(r);
    }
  }
}
} // namespace native
#endif
