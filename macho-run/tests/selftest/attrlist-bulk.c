/* getattrlistbulk keeps its position in the open directory: threads that list directories of their own, a descriptor
   number that is used again, dup, lseek and fork, entries removed while the directory is listed, and threads that
   share a descriptor. The exit code is the number of the first check that fails. */
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/attr.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

static int n;
#define CHECK(c)                                                                                                       \
  do {                                                                                                                 \
    n++;                                                                                                               \
    if (!(c)) {                                                                                                        \
      fprintf(stderr, "check %d: %s (line %d)\n", n, #c, __LINE__);                                                    \
      return n;                                                                                                        \
    }                                                                                                                  \
  } while (0)

enum { THREADS = 4, FILES = 20, MANY = 600 };

static char dir[] = "/tmp/attrlist-bulk.XXXXXX";
static int rounds = 50;

static int openDir(int i) {
  char p[64];

  snprintf(p, sizeof p, "%s/%d", dir, i);
  return open(p, O_RDONLY | O_DIRECTORY);
}

/* Adds one to SEEN[k] for every entry <k> of a call with a buffer of SIZE bytes, and removes it with REMOVE. */
static int list(int fd, size_t size, int* seen, int remove) {
  struct attrlist al;
  char buf[4096];
  char* p = buf;

  memset(&al, 0, sizeof al);
  al.bitmapcount = ATTR_BIT_MAP_COUNT;
  al.commonattr = ATTR_CMN_RETURNED_ATTRS | ATTR_CMN_NAME;
  int count = getattrlistbulk(fd, &al, buf, size, 0);

  for (int i = 0; i < count; i++) {
    attrreference_t* r = (attrreference_t*)(p + 4 + sizeof(attribute_set_t));
    const char* name = (char*)r + r->attr_dataoffset;

    __atomic_add_fetch(&seen[atoi(name)], 1, __ATOMIC_SEQ_CST);
    if (remove)
      unlinkat(fd, name, 0);
    p += *(unsigned*)p;
  }

  return count;
}

static int allOnce(const int* seen, int count) {
  for (int i = 0; i < count; i++)
    if (seen[i] != 1)
      return 0;
  return 1;
}

static void* own(void* arg) {
  for (int i = 0; i < rounds; i++) {
    int seen[FILES] = {0}, r, fd = openDir((int)(long)arg);

    while ((r = list(fd, 300, seen, 0)) > 0)
      ;
    close(fd);
    if (r || !allOnce(seen, FILES))
      return NULL;
  }

  return (void*)1;
}

static int shared, sharedSeen[MANY];

static void* together(void* arg) {
  int r;

  (void)arg;
  while ((r = list(shared, 300, sharedSeen, 0)) > 0)
    ;
  return (void*)(long)(r == 0);
}

static int run(void* (*f)(void*)) {
  pthread_t t[THREADS];
  int ok = 0;

  for (long i = 0; i < THREADS; i++)
    pthread_create(&t[i], NULL, f, (void*)i);

  for (int i = 0; i < THREADS; i++) {
    void* r;

    pthread_join(t[i], &r);
    ok += r != NULL;
  }

  return ok == THREADS;
}

static int positions(void) {
  int seen[FILES] = {0}, first[FILES] = {0}, fd = openDir(0), copy, status;

  /* The next directory gets the number of one that was read in part. */
  CHECK(list(fd, 300, first, 0) > 0);
  close(fd);
  CHECK(openDir(1) == fd);
  CHECK(list(fd, 4096, seen, 0) == FILES && allOnce(seen, FILES));

  /* The end stays the end until lseek goes back to the start. */
  CHECK(list(fd, 4096, seen, 0) == 0);
  CHECK(lseek(fd, 0, SEEK_SET) == 0);
  memset(seen, 0, sizeof seen);

  /* A copy of the descriptor and a fork child move the same position. */
  CHECK(list(fd, 300, seen, 0) > 0);
  CHECK((copy = dup(fd)) >= 0 && list(copy, 300, seen, 0) > 0);
  pid_t pid = fork();

  if (pid == 0)
    _exit(list(fd, 300, first, 0));
  CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) > 0);

  int left = FILES - WEXITSTATUS(status);

  while (list(fd, 300, seen, 0) > 0)
    ;

  for (int i = 0; i < FILES; i++) {
    CHECK(seen[i] <= 1);
    left -= seen[i];
  }

  CHECK(left == 0);
  close(copy);
  close(fd);
  return 0;
}

int main(void) {
  int r, seen[FILES] = {0}, fd;
  char p[64];

  if (getenv("TURNS"))
    rounds = 3;
  CHECK(mkdtemp(dir));

  for (int i = 0; i <= THREADS; i++) {
    snprintf(p, sizeof p, "%s/%d", dir, i);
    CHECK(mkdir(p, 0700) == 0);

    for (int k = 0; k < (i == THREADS ? MANY : FILES); k++) {
      snprintf(p, sizeof p, "%s/%d/%d", dir, i, k);
      close(open(p, O_CREAT | O_WRONLY, 0600));
    }
  }

  if ((r = positions()))
    return r;
  CHECK(run(own));
  shared = openDir(THREADS);
  CHECK(run(together));
  CHECK(allOnce(sharedSeen, MANY));

  /* Removing what was listed skips no entry. */
  fd = openDir(0);
  while ((r = list(fd, 300, seen, 1)) > 0)
    ;
  CHECK(r == 0 && allOnce(seen, FILES));

  for (int i = 0; i <= THREADS; i++) {
    for (int k = 0; i && k < (i == THREADS ? MANY : FILES); k++) {
      snprintf(p, sizeof p, "%s/%d/%d", dir, i, k);
      CHECK(unlink(p) == 0);
    }
    snprintf(p, sizeof p, "%s/%d", dir, i);
    CHECK(rmdir(p) == 0);
  }

  CHECK(rmdir(dir) == 0);
  return 0;
}
