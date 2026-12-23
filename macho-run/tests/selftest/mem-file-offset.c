/* File mappings at offsets of one page of the program (4 KB on x86 and 32-bit ARM), which the host need not accept:
   its pages can be larger. MAP_SHARED writes reach the file, MAP_PRIVATE writes do not, the last page of the file
   ends in zeros, a part can be unmapped or protected and the rest stays, fork shares the shared mappings. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static int errors;

static void check(int ok, const char* what, int k) {
  if (!ok) {
    fprintf(stderr, "mem-file-offset: %s (page %d, errno %d)\n", what, k, errno);
    errors++;
  }
}

static size_t pg;

static unsigned char pattern(size_t i) {
  return (unsigned char)(i / pg * 16 + i % 251 + 1);
}

static unsigned char at(int fd, off_t off) {
  unsigned char c = 0xee;
  pread(fd, &c, 1, off);
  return c;
}

static int same(const unsigned char* p, size_t off, size_t n) {
  for (size_t i = 0; i < n; i++)
    if (p[i] != pattern(off + i))
      return 0;
  return 1;
}

int main(void) {
  pg = (size_t)getpagesize();
  size_t size = 9 * pg + 100, i;
  char path[64];
  unsigned char *a, *b, *c, *anon;
  struct stat st;
  int fd, k, status;
  pid_t pid;

  snprintf(path, sizeof path, "/tmp/macho-run-mem-offset-%d", (int)getpid());
  fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0600);
  if (fd < 0)
    return 2;
  for (i = 0; i < size; i++) {
    unsigned char v = pattern(i);
    if (write(fd, &v, 1) != 1)
      return 2;
  }

  for (k = 1; k <= 5; k++) {
    a = mmap(0, 2 * pg, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)(k * pg));
    b = mmap(0, 2 * pg, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, (off_t)(k * pg));
    check(a != MAP_FAILED && b != MAP_FAILED, "mmap", k);
    if (a == MAP_FAILED || b == MAP_FAILED)
      return 1;
    check(same(a, k * pg, 2 * pg) && same(b, k * pg, 2 * pg), "a mapping reads the file from its offset", k);
    b[1] = 0;
    check(at(fd, (off_t)(k * pg + 1)) == pattern(k * pg + 1), "a write to MAP_PRIVATE stays private", k);
    a[pg + 7] = 0x5a;
    check(at(fd, (off_t)((k + 1) * pg + 7)) == 0x5a, "a write to MAP_SHARED reaches the file", k);
    a[pg + 7] = pattern((k + 1) * pg + 7);
    check(msync(a + pg, pg, MS_SYNC) == 0, "msync of the second page", k);
    check(munmap(a, 2 * pg) == 0 && munmap(b, 2 * pg) == 0, "munmap", k);
  }

  /* The file ends inside the last page. */
  a = mmap(0, 3 * pg, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)(9 * pg));
  b = mmap(0, 3 * pg, PROT_READ, MAP_PRIVATE, fd, (off_t)(9 * pg));
  check(a != MAP_FAILED && b != MAP_FAILED, "mmap across the end of the file", 9);
  if (a == MAP_FAILED || b == MAP_FAILED)
    return 1;
  check(same(a, 9 * pg, 100) && same(b, 9 * pg, 100), "the last bytes of the file", 9);
  check(a[100] == 0 && a[pg - 1] == 0 && b[100] == 0 && b[pg - 1] == 0, "zeros after the end of the file", 9);
  a[99] = 0x42;
  a[200] = 0x43;
  check(msync(a, pg, MS_SYNC) == 0, "msync of the last page", 9);
  check(at(fd, (off_t)(9 * pg + 99)) == 0x42, "a write before the end of the file", 9);
  check(fstat(fd, &st) == 0 && st.st_size == (off_t)size, "a write after the end leaves the size", 9);
  munmap(a, 3 * pg);
  munmap(b, 3 * pg);

  /* Parts of a mapping go; the rest still is the file. */
  a = mmap(0, 8 * pg, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)pg);
  b = mmap(0, 8 * pg, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, (off_t)pg);
  check(a != MAP_FAILED && b != MAP_FAILED, "mmap of 8 pages", 1);
  if (a == MAP_FAILED || b == MAP_FAILED)
    return 1;
  check(munmap(a, pg) == 0 && munmap(b, pg) == 0, "munmap of the first page", 1);
  check(munmap(a + 3 * pg, pg) == 0 && munmap(b + 3 * pg, pg) == 0, "munmap of a page in the middle", 4);
  check(munmap(a + 7 * pg, pg) == 0 && munmap(b + 7 * pg, pg) == 0, "munmap of the last page", 8);
  for (k = 1; k < 7; k++) {
    if (k == 3)
      continue;
    check(same(a + k * pg, (k + 1) * pg, pg) && same(b + k * pg, (k + 1) * pg, pg), "a page stays", k);
    a[k * pg + 3] = 0x33;
    check(at(fd, (off_t)((k + 1) * pg + 3)) == 0x33, "a page stays shared", k);
    a[k * pg + 3] = pattern((k + 1) * pg + 3);
    b[k * pg + 4] = 0x34;
    check(at(fd, (off_t)((k + 1) * pg + 4)) == pattern((k + 1) * pg + 4), "a page stays private", k);
  }
  check(mprotect(a + 2 * pg, pg, PROT_READ) == 0 && a[2 * pg + 9] == pattern(3 * pg + 9), "mprotect of a page", 2);
  a[pg + 9] = pattern(2 * pg + 9);
  check(mprotect(a + 2 * pg, pg, PROT_READ | PROT_WRITE) == 0, "mprotect back", 2);

  /* fork: the shared mappings stay shared, the private ones are copied. */
  anon = mmap(0, 3 * pg, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
  check(anon != MAP_FAILED && munmap(anon, pg) == 0, "shared anonymous memory without its first page", 0);
  if (anon == MAP_FAILED)
    return 1;
  pid = fork();
  if (pid == 0) {
    a[pg] = 0x61;
    b[pg] = 0x62;
    anon[pg] = 0x63;
    anon[3 * pg - 1] = 0x64;
    _exit(0);
  }
  check(pid > 0 && waitpid(pid, &status, 0) == pid && status == 0, "fork", 0);
  check(a[pg] == 0x61 && at(fd, (off_t)(2 * pg)) == 0x61, "a write of the child to a shared file mapping", 1);
  check(b[pg] == pattern(2 * pg), "a write of the child to a private mapping", 1);
  check(anon[pg] == 0x63 && anon[3 * pg - 1] == 0x64, "a write of the child to shared anonymous memory", 1);
  munmap(anon + pg, 2 * pg);
  munmap(a + pg, 6 * pg);
  munmap(b + pg, 6 * pg);

  /* MAP_FIXED of a file at an offset between other pages. */
  c = mmap(0, 4 * pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  check(c != MAP_FAILED, "anonymous memory", 0);
  if (c == MAP_FAILED)
    return 1;
  memset(c, 0x11, 4 * pg);
  check(mmap(c + pg, pg, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, (off_t)(5 * pg)) == c + pg,
        "MAP_FIXED of a file", 5);
  check(same(c + pg, 5 * pg, pg) && c[pg - 1] == 0x11 && c[2 * pg] == 0x11, "the pages around stay", 5);
  munmap(c, 4 * pg);

  close(fd);
  unlink(path);
  if (errors)
    return 1;
  puts("mem-file-offset ok");
  return 0;
}
