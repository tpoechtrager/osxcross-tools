// Mappings at file offsets of 16 TiB and around. The mapping never shows another part of the file. A 32-bit program in
// the native mode is refused with EOVERFLOW from 16 TiB on (its helper takes page numbers of 32 bits), before anything
// changes; macOS maps pages behind the end of the file there.
#include <errno.h>
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define FAR (1ull << 44)

static sigjmp_buf env;
static void on_fault(int sig) { siglongjmp(env, sig); }

// The byte at P, or -1 when it cannot be read.
static int peek(const volatile char *p) {
  if (sigsetjmp(env, 1))
    return -1;

  return *p;
}

static int fails, fd;
static size_t page;

static void check(int flags, off_t off, size_t size, int fixed) {
  char *victim = 0;

  if (fixed) {
    victim = mmap(0, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    memset(victim, 'S', size);
  }

  errno = 0;
  char *p = mmap(victim, size, PROT_READ, flags | (fixed ? MAP_FIXED : 0), fd, off);
  int ok;

  if (p == MAP_FAILED) // only the refusal of what the helper cannot express
    ok = sizeof(void *) == 4 && (unsigned long long)off >= FAR && errno == EOVERFLOW && (!fixed || peek(victim) == 'S');
  else {
    ok = 1;

    for (size_t at = 0; at < size; at += page)
      ok &= peek(p + at) != 'A' && peek(p + at) != 'S';
  }

  if (!ok) {
    fprintf(stderr, "mmap-far-offset: flags %d, offset %#llx, size %zu, fixed %d: %p, errno %d, first byte %d\n", flags,
            (unsigned long long)off, size, fixed, p, errno, p == MAP_FAILED ? 0 : peek(p));
    fails++;
  }
}

// A private mapping of the last page below 16 TiB and of the one behind it, in a file that ends there: the second
// page faults. Only some file systems of the host take such a file, such as that of /dev/shm.
static void check_end(void) {
  char name[64];
  snprintf(name, sizeof name, "/dev/shm/mmap-far-offset.%d", (int)getpid());
  int big = open(name, O_RDWR | O_CREAT | O_TRUNC, 0600);

  if (big < 0)
    return;

  unlink(name);

  if (!ftruncate(big, (off_t)FAR)) {
    char *p = mmap(0, 2 * page, PROT_READ, MAP_PRIVATE, big, (off_t)(FAR - page));

    if (p == MAP_FAILED || peek(p) != 0 || peek(p + page) != -1) {
      fprintf(stderr, "mmap-far-offset: the end of a file of 16 TiB: %p, errno %d\n", p, errno);
      fails++;
    }
  }

  close(big);
}

int main(void) {
  signal(SIGBUS, on_fault);
  signal(SIGSEGV, on_fault);
  page = (size_t)getpagesize();
  fd = open("mmap-far-offset.bin", O_RDWR | O_CREAT | O_TRUNC, 0600);
  char buf[16384];
  memset(buf, 'A', sizeof buf);

  if (fd < 0 || write(fd, buf, sizeof buf) != sizeof buf)
    return 2;

  for (int fixed = 0; fixed < 2; fixed++) {
    const int flags[] = {MAP_SHARED, MAP_PRIVATE};

    for (int i = 0; i < 2; i++) {
      check(flags[i], (off_t)FAR, page, fixed);
      check(flags[i], (off_t)(FAR - page), page, fixed);
      check(flags[i], (off_t)(FAR - page), 2 * page, fixed);
    }
  }

  check_end();
  unlink("mmap-far-offset.bin");

  if (fails)
    return 1;

  puts("mmap-far-offset: ok");
  return 0;
}
