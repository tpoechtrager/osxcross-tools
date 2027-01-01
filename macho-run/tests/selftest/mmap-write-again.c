// The first write to a private mapping of a large file, again and again at one address with one instruction: after
// unmapping, and with another thread that maps the file anew while the writer makes no system call.
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define SIZE (2 << 20)
#define ROUNDS 30

static int fd;
static char *at;
static int mapped, written;

static __attribute__((noinline)) void put(volatile char *p, char v) { *p = v; }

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

  unlink("mmap-write-again.bin");
  puts("mmap-write-again: ok");
  return 0;
}
