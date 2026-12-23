/* mmap of a file: MAP_PRIVATE is a copy, MAP_SHARED writes reach the file, read() and the other mappings of the
   file, an offset maps the pages from there, the partial last page ends in zeros. A shared mapping of a read-only
   descriptor cannot be made writable. munmap of a part and madvise leave the file alone. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static int errors;

static void check(int ok, const char* what) {
  if (!ok) {
    fprintf(stderr, "mem-file: %s (errno %d)\n", what, errno);
    errors++;
  }
}

static unsigned char at(int fd, off_t off) {
  unsigned char c = 0xee;
  pread(fd, &c, 1, off);
  return c;
}

int main(void) {
  size_t pg = (size_t)getpagesize(), size = 3 * pg + 100, i;
  char path[64];
  unsigned char buf[256], *a, *b, *c, *p;
  int fd, ro;

  snprintf(path, sizeof path, "/tmp/macho-run-mem-file-%d", (int)getpid());
  fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0600);
  if (fd < 0)
    return 2;
  for (i = 0; i < size; i += sizeof buf) {
    for (size_t j = 0; j < sizeof buf; j++)
      buf[j] = (unsigned char)((i + j) * 7 / pg + (i + j));
    write(fd, buf, size - i < sizeof buf ? size - i : sizeof buf);
  }
  ro = open(path, O_RDONLY);

  /* Reads see the file. */
  p = mmap(0, size, PROT_READ, MAP_PRIVATE, fd, 0);
  check(p != MAP_FAILED, "MAP_PRIVATE");
  for (i = 0; p != MAP_FAILED && i < size; i++)
    if (p[i] != at(fd, i)) {
      check(0, "MAP_PRIVATE differs from the file");
      break;
    }
  check(p == MAP_FAILED || (p[size] == 0 && p[4 * pg - 1] == 0), "zeros after the end of the file");

  /* MAP_SHARED: two mappings and the file are the same bytes. */
  a = mmap(0, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  b = mmap(0, 2 * pg, PROT_READ | PROT_WRITE, MAP_SHARED, fd, pg);
  check(a != MAP_FAILED && b != MAP_FAILED, "MAP_SHARED");
  if (a == MAP_FAILED || b == MAP_FAILED)
    return 1;
  check(a[pg + 5] == b[5] && b[pg] == at(fd, 2 * pg), "the offset maps the pages from there");
  a[pg + 5] = 0x5a;
  check(b[5] == 0x5a, "a write shows in the other mapping");
  check(at(fd, pg + 5) == 0x5a, "a write reaches the file");
  b[pg + 1] = 0xa5;
  check(a[2 * pg + 1] == 0xa5 && at(fd, 2 * pg + 1) == 0xa5, "a write through the offset mapping");
  check(p[pg + 5] != 0x5a || at(fd, pg + 5) != 0x5a, "MAP_PRIVATE is a copy");
  buf[0] = 0x77;
  pwrite(fd, buf, 1, 2 * pg + 2);
  check(a[2 * pg + 2] == 0x77 && b[pg + 2] == 0x77, "write() shows in the mappings");
  check(msync(a, size, MS_SYNC) == 0 && msync(b, 2 * pg, MS_ASYNC) == 0, "msync");

  /* MAP_PRIVATE and writable: the file stays as it is. */
  c = mmap(0, pg, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);
  check(c != MAP_FAILED, "writable MAP_PRIVATE");
  if (c != MAP_FAILED) {
    unsigned char old = at(fd, 3);
    c[3] = old + 1;
    check(at(fd, 3) == old && a[3] == old, "a write to MAP_PRIVATE stays private");
  }

  /* munmap of a part, madvise: the rest still maps the file and the file keeps its data. */
  check(munmap(b, pg) == 0, "munmap of the first page");
  check(b[pg + 1] == 0xa5, "the second page stays");
  check(madvise(a, size, MADV_DONTNEED) == 0 && madvise(a, size, MADV_FREE) == 0, "madvise");
  check(at(fd, pg + 5) == 0x5a && a[pg + 5] == 0x5a && b[pg + 1] == 0xa5, "the file keeps its data");
  munmap(b + pg, pg);

  /* The descriptor decides what MAP_SHARED may do. */
  if (ro >= 0) {
    unsigned char* r = mmap(0, pg, PROT_READ | PROT_WRITE, MAP_SHARED, ro, 0);
    check(r == MAP_FAILED && errno == EACCES, "writable MAP_SHARED of a read-only descriptor is EACCES");
    r = mmap(0, pg, PROT_READ, MAP_SHARED, ro, 0);
    check(r != MAP_FAILED && r[pg / 2] == a[pg / 2], "read-only MAP_SHARED");
    check(r == MAP_FAILED || (mprotect(r, pg, PROT_READ | PROT_WRITE) == -1 && errno == EACCES),
          "mprotect of a read-only MAP_SHARED to PROT_WRITE is EACCES");
    a[pg / 2] ^= 0xff;
    check(r == MAP_FAILED || r[pg / 2] == a[pg / 2], "read-only MAP_SHARED sees writes");
    check(mmap(0, pg, PROT_READ, MAP_PRIVATE, fd, 1) == MAP_FAILED && errno == EINVAL, "an unaligned offset");
  }
  {
    int wo = open(path, O_WRONLY);
    check(wo >= 0 && mmap(0, pg, PROT_READ, MAP_SHARED, wo, 0) == MAP_FAILED && errno == EACCES,
          "mmap of a write-only descriptor is EACCES");
    close(wo);
  }

  /* MAP_FIXED of a file over anonymous memory. */
  c = mmap(0, 2 * pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  check(mmap(c + pg, pg, PROT_READ, MAP_SHARED | MAP_FIXED, fd, pg) == c + pg && c[pg + 5] == 0x5a,
        "MAP_FIXED of a file");
  munmap(c, 2 * pg);

  munmap(a, size);
  close(fd);
  unlink(path);
  if (errors)
    return 1;
  puts("mem-file ok");
  return 0;
}
