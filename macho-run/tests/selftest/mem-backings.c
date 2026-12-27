// The memory of mappings comes from several memfds of the loader (--native with real threads): it has its contents and
// zeros elsewhere, also after a fork, and there is memory when the loader has no descriptor left for another memfd
// (NO_DESCRIPTORS=1).
// EXPECT: the number of memfds that the loader should use, as its /proc/self/maps lists them; 0 for no such list.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(x)                                                            \
  do {                                                                      \
    if (!(x)) {                                                             \
      printf("line %d: %s (errno %d)\n", __LINE__, #x, errno);              \
      fflush(stdout);                                                       \
      _exit(1);                                                             \
    }                                                                       \
  } while (0)

enum { MAPPINGS = 100, SIZE = 0x40000, WORDS = SIZE / sizeof(unsigned), STEP = 0x4000 / sizeof(unsigned) };

static unsigned* maps[MAPPINGS];

static void* anonymous(size_t size, int flags) {
  void* p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_ANON | flags, -1, 0);

  return p == MAP_FAILED ? NULL : p;
}

// Every second page of each mapping has a value.
static void fill(unsigned value) {
  for (unsigned i = 0; i < MAPPINGS; i++)
    for (unsigned w = 0; w < WORDS; w += 2 * STEP)
      maps[i][w] = value + i * WORDS + w;
}

static void compare(unsigned value) {
  for (unsigned i = 0; i < MAPPINGS; i++)
    for (unsigned w = 0; w < WORDS; w += STEP)
      CHECK(maps[i][w] == (w % (2 * STEP) ? 0 : value + i * WORDS + w));
}

// Maps every second one again: fresh memory.
static void replace(void) {
  for (unsigned i = 0; i < MAPPINGS; i += 2) {
    CHECK(munmap(maps[i], SIZE) == 0 && (maps[i] = anonymous(SIZE, MAP_PRIVATE)) != NULL);
    for (unsigned w = 0; w < WORDS; w += STEP)
      CHECK(maps[i][w] == 0);
  }
}

// The memfds of ordinary mappings in the maps of the loader. A mapping that is shared has one of its own, there is none
// yet.
static int count_memfds(void) {
  static char text[1 << 20];
  static unsigned long seen[1000];
  int fd = open("/proc/self/maps", O_RDONLY), n = 0;
  size_t len = 0;
  ssize_t k;

  if (fd < 0)
    return -1;
  while (len < sizeof text - 1 && (k = read(fd, text + len, sizeof text - 1 - len)) > 0)
    len += (size_t)k;
  close(fd);

  for (char* line = strtok(text, "\n"); line; line = strtok(NULL, "\n")) {
    unsigned long inode;
    int i = 0;

    if (!strstr(line, "/memfd:macho-run-guest") || sscanf(line, "%*s %*s %*s %*s %lu", &inode) != 1)
      continue;
    while (i < n && seen[i] != inode)
      i++;
    if (i == n && n < 1000)
      seen[n++] = inode;
  }
  return n;
}

static void in_child(void (*f)(unsigned), unsigned value) {
  int st;
  pid_t pid = fork();

  CHECK(pid >= 0);
  if (!pid) {
    f(value);
    _exit(0);
  }
  CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0);
}

static void grandchild(unsigned value) {
  compare(value);
  replace();
  fill(value + 1);
  compare(value + 1);
}

static void child(unsigned value) {
  compare(value);
  replace();
  fill(value + 2);
  in_child(grandchild, value + 2);
  compare(value + 2);
}

// Every shared mapping takes a descriptor of the loader.
static void no_descriptors(unsigned value) {
  static unsigned* shared[2000];
  int n = 0;

  while (n < 2000 && (shared[n] = anonymous(0x4000, MAP_SHARED)))
    *shared[n] = (unsigned)n + 1, n++;
  CHECK(n > 0);
  replace();
  fill(value);
  compare(value);
  for (int i = 0; i < n; i++)
    CHECK(*shared[i] == (unsigned)i + 1);
}

int main(void) {
  const char* expect = getenv("EXPECT");

  for (int i = 0; i < MAPPINGS; i++)
    CHECK((maps[i] = anonymous(SIZE, MAP_PRIVATE)) != NULL);
  fill(1);
  compare(1);

  if (expect && atoi(expect)) {
    int n = count_memfds();

    if (n != atoi(expect))
      printf("%d memfds\n", n);
    CHECK(n == atoi(expect));
  }

  // A child gives out memory of its own: the next mapping here has zeros.
  in_child(child, 1);
  compare(1);
  replace();
  fill(1);
  if (getenv("NO_DESCRIPTORS"))
    in_child(no_descriptors, 7);
  compare(1);
  puts("mem-backings: ok");
  return 0;
}
