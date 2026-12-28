// Mappings of 2 MB and more start at a multiple of 2 MB, or their contents behind a header page do (64-bit programs).
// EXPECT=1 (--native): the offset in the memfd of the loader has the same place within 2 MB as the address, also after
// a fork, so that the kernel can use huge pages.
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(x)                                               \
  do {                                                         \
    if (!(x)) {                                                \
      printf("line %d: %s (errno %d)\n", __LINE__, #x, errno); \
      fflush(stdout);                                          \
      _exit(1);                                                \
    }                                                          \
  } while (0)

enum { HUGE = 2 << 20, N = 12 };

static char* map(size_t size) {
  char* p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);

  CHECK(p != MAP_FAILED);
  return p;
}

static size_t read_file(const char* name, char* text, size_t room) {
  int fd = open(name, O_RDONLY);
  size_t n = 0;
  ssize_t k;

  CHECK(fd >= 0);
  while ((k = read(fd, text + n, room - 1 - n)) > 0)
    n += (size_t)k;
  close(fd);
  text[n] = 0;
  return n;
}

static char text[1 << 20];

static int first_child(int pid) {
  char name[64];

  snprintf(name, sizeof name, "/proc/%d/task/%d/children", pid, pid);
  CHECK(read_file(name, text, sizeof text) > 0);
  return atoi(text);
}

// The process with the memory of the program. The loader has the process id that the program sees, and the helper is its
// child. A fork copies both, so the helper of a forked program is a child of the helper of its parent.
static int helper;

// The offset of the page at P in its file.
static unsigned long long offset_of(const char* p) {
  char name[64];

  snprintf(name, sizeof name, "/proc/%d/maps", helper);
  read_file(name, text, sizeof text);
  for (char* line = strtok(text, "\n"); line; line = strtok(NULL, "\n")) {
    unsigned long long start, end, off;

    if (sscanf(line, "%llx-%llx %*s %llx", &start, &end, &off) == 3 && start <= (uintptr_t)p && (uintptr_t)p < end)
      return off + ((uintptr_t)p - start);
  }
  CHECK(!"found");
  return 0;
}

static char* maps[N];
static size_t sizes[N];

static void check_offsets(void) {
  for (int i = 0; i < N; i++)
    if (sizes[i] >= HUGE)
      CHECK(offset_of(maps[i]) % HUGE == (uintptr_t)maps[i] % HUGE);
}

int main(void) {
  const char* expect = getenv("EXPECT");
  const size_t page = (size_t)getpagesize();
  int st;

  for (int i = 0; i < N; i++) {
    size_t header = i % 3 == 2 ? page : 0;

    // Between them small ones, which leave the next address and offset somewhere.
    sizes[i] = i % 2 ? page * (size_t)(i + 1) : (size_t)HUGE * (1 + i % 4) + header;
    maps[i] = map(sizes[i]);
    if (sizes[i] >= HUGE && sizeof(void*) == 8)
      CHECK(((uintptr_t)maps[i] + header) % HUGE == 0);
    memset(maps[i], i + 1, sizes[i]);
  }
  for (int i = 0; i < N; i++)
    CHECK(maps[i][0] == i + 1 && maps[i][sizes[i] - 1] == i + 1);
  if (expect && atoi(expect)) {
    helper = first_child(getpid());
    check_offsets();
  }

  pid_t pid = fork();
  CHECK(pid >= 0);
  if (!pid) {
    for (int i = 0; i < N; i++)
      CHECK(maps[i][0] == i + 1 && maps[i][sizes[i] - 1] == i + 1);
    if (expect && atoi(expect)) {
      helper = first_child(helper);
      check_offsets();
    }
    _exit(0);
  }
  CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0);

  // The gap between two large mappings is used for small ones.
  char* a = map(3 * HUGE + page * 40);
  char* b = map(HUGE);
  if (sizeof(void*) == 8) {
    CHECK((uintptr_t)a % HUGE == 0 && (uintptr_t)b % HUGE == 0);
    int between = 0;
    for (int i = 0; i < 2000 && !between; i++) {
      char* c = map(page);
      between = c > a && c < b;
    }
    CHECK(b < a || between);
  }
  puts("huge-pages: ok");
  return 0;
}
