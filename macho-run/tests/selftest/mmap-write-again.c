// The first write to a private mapping of a large file, again and again at one address with one instruction: after
// unmapping, with another thread that maps the file anew while the writer makes no system call, and in the child of a
// vfork. And the first read behind the end of a small file in its last page, which takes a repair where the host has
// smaller pages than the program.
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#define SIZE (2 << 20)
#define ROUNDS 30

static int fd;
static char *at;
static int mapped, written;

static __attribute__((noinline)) void put(volatile char *p, char v) { *p = v; }
static __attribute__((noinline)) char get(volatile char *p) { return *p; }

static int map(void) {
  return mmap(at, SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, fd, 0) == MAP_FAILED;
}

static void *writer(void *arg) {
  for (int i = 1; i <= ROUNDS; i++) {
    while (__atomic_load_n(&mapped, __ATOMIC_ACQUIRE) != i) {
    }

    put(at, (char)i);

    if (*at != (char)i)
      return "lost";

    __atomic_store_n(&written, i, __ATOMIC_RELEASE);
  }

  return arg;
}

int main(void) {
  fd = open("mmap-write-again.bin", O_RDWR | O_CREAT | O_TRUNC, 0600);
  char *buf = malloc(SIZE);
  memset(buf, 'A', SIZE);

  if (fd < 0 || write(fd, buf, SIZE) != SIZE)
    return 2;

  at = mmap(0, SIZE, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);

  if (at == MAP_FAILED)
    return 2;

  for (int i = 0; i < ROUNDS; i++) {
    if (map())
      return 2;

    put(at, 'B');

    if (*at != 'B' || at[1] != 'A' || munmap(at, SIZE))
      return 1;
  }

  // the stack of the thread must not go there
  if (mmap(at, SIZE, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) == MAP_FAILED)
    return 2;

  pthread_t t;
  void *result;

  if (pthread_create(&t, 0, writer, 0))
    return 2;

  for (int i = 1; i <= ROUNDS; i++) {
    if (map())
      return 2;

    __atomic_store_n(&mapped, i, __ATOMIC_RELEASE);

    while (__atomic_load_n(&written, __ATOMIC_ACQUIRE) != i)
      usleep(100);
  }

  if (pthread_join(t, &result) || result)
    return 1;

  pid_t pid = vfork();

  if (!pid) {
    for (int i = 0; i < ROUNDS; i++) {
      if (map())
        _exit(2);

      put(at, 'C');

      if (*at != 'C' || at[1] != 'A')
        _exit(1);
    }

    _exit(0);
  }

  int status;

  if (waitpid(pid, &status, 0) != pid || status)
    return 3;

  int small = open("mmap-write-again.small", O_RDWR | O_CREAT | O_TRUNC, 0600);
  size_t page = getpagesize();

  if (small < 0 || write(small, buf, 100) != 100)
    return 2;

  for (int i = 0; i < ROUNDS; i++) {
    if (mmap(at, page, PROT_READ, MAP_SHARED | MAP_FIXED, small, 0) == MAP_FAILED)
      return 2;

    if (get(at + page - 1) != 0 || get(at) != 'A')
      return 4;
  }

  unlink("mmap-write-again.small");
  unlink("mmap-write-again.bin");
  puts("mmap-write-again: ok");
  return 0;
}
