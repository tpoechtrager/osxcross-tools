/* fork copies the process: parent and child see their own changes of the memory, the registers, the working directory
   and the descriptors, and not those of the other. The exit code is the number of the first check that fails. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

#define SIZE (3 << 20)

static int n;
#define CHECK(c)                                                                                                       \
  do {                                                                                                                 \
    n++;                                                                                                               \
    if (!(c)) {                                                                                                        \
      fprintf(stderr, "check %d: %s (line %d)\n", n, #c, __LINE__);                                                    \
      return n;                                                                                                        \
    }                                                                                                                  \
  } while (0)

static int data = 1, bss;
#ifndef __arm__
static __thread int tls = 1;
#endif
static pthread_key_t key;
static char *heap, *map, *untouched;
static int to_child[2], to_parent[2];

static int turn(int out, int in) { /* wakes the other process and waits for it */
  char c = 'x';
  return (out < 0 || write(out, &c, 1) == 1) && (in < 0 || read(in, &c, 1) == 1);
}

static int values(volatile int* stack, int v) {
#ifndef __arm__
  if (tls != v)
    return 0;
#endif
  return data == v && bss == v && *stack == v && heap[0] == v && heap[SIZE - 1] == v && map[SIZE / 2] == v &&
         pthread_getspecific(key) == (void*)(long)v && errno == v;
}

static void set(volatile int* stack, int v) {
#ifndef __arm__
  tls = v;
#endif
  data = bss = v;
  *stack = v;
  memset(heap, v, SIZE);
  map[SIZE / 2] = (char)v;
  pthread_setspecific(key, (void*)(long)v);
  errno = v;
}

static int child(volatile int* stack, const char* dir) {
  char cwd[1024], other[1024];

  errno = 1; /* not kept on macOS */
  CHECK(values(stack, 1));
  set(stack, 2);
  CHECK(chdir("/") == 0 && getcwd(cwd, sizeof(cwd)) && !strcmp(cwd, "/"));
  CHECK(untouched[SIZE - 1] == 0);
  char* more = mmap(NULL, SIZE, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
  CHECK(more != MAP_FAILED);
  memset(more, 5, SIZE);
  CHECK(munmap(untouched, SIZE) == 0);
  errno = 2;
  CHECK(turn(to_parent[1], to_child[0])); /* the parent has set 3 now */
  errno = 2;
  CHECK(values(stack, 2) && more[SIZE - 1] == 5);
  CHECK(getcwd(other, sizeof(other)) && !strcmp(other, "/") && strcmp(dir, "/"));
  CHECK(mprotect(more, SIZE, PROT_READ) == 0 && more[7] == 5);
  return 77;
}

static double sum(double a, double b, double c, double d, long i, long j, long k, pid_t* pid) {
  *pid = fork(); /* the registers of the caller's values, floating point also */
  return a + 2 * b + 4 * c + 8 * d + (double)(i + 2 * j + 4 * k);
}

int main(void) {
  volatile int stack = 1;
  char dir[1024], again[1024];
  int st;
  pid_t pid;

  CHECK(chdir("/tmp") == 0 && getcwd(dir, sizeof(dir)));
  CHECK(pthread_key_create(&key, NULL) == 0 && pipe(to_child) == 0 && pipe(to_parent) == 0);
  heap = malloc(SIZE);
  map = mmap(NULL, SIZE, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
  untouched = mmap(NULL, SIZE, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
  CHECK(heap && map != MAP_FAILED && untouched != MAP_FAILED);

  set(&stack, 1);
  pid = fork();
  if (pid == 0)
    _exit(child(&stack, dir));
  CHECK(pid > 0);
  CHECK(turn(-1, to_parent[0])); /* the child has set 2 */
  errno = 1;
  CHECK(values(&stack, 1));
  CHECK(getcwd(again, sizeof(again)) && !strcmp(dir, again));
  CHECK(untouched[1] == 0);
  untouched[1] = 9;
  set(&stack, 3);
  CHECK(turn(to_child[1], -1));
  CHECK(waitpid(pid, &st, 0) == pid);
  CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 77);
  errno = 3;
  CHECK(values(&stack, 3) && untouched[1] == 9);

  volatile double one = 1;
  double s = sum(one, one / 2, one / 4, one * 1e10, 5, 6, 7, &pid);
  CHECK(s == 3 + 8e10 + 45);
  if (pid == 0)
    _exit(0);
  CHECK(waitpid(pid, &st, 0) == pid && st == 0);

  /* A descriptor that one process closes stays open in the other; the file offset is common. */
  char name[] = "/tmp/fork-copy.XXXXXX", buf[4];
  int fd = mkstemp(name);
  CHECK(fd >= 0 && unlink(name) == 0);
  pid = fork();
  if (pid == 0) {
    write(fd, "abc", 3);
    close(fd);
    _exit(0);
  }
  CHECK(waitpid(pid, &st, 0) == pid && st == 0);
  CHECK(lseek(fd, 0, SEEK_CUR) == 3 && pread(fd, buf, 3, 0) == 3 && !memcmp(buf, "abc", 3));

  /* A child forks again, and the grandchild too. Each has the changes of the ones before it. */
  data = 10;
  pid = fork();
  if (pid == 0) {
    data++;
    pid = fork();
    if (pid == 0) {
      data++;
      pid = fork();
      if (pid == 0)
        _exit(data == 12 ? 40 : 1);
      if (waitpid(pid, &st, 0) != pid || !WIFEXITED(st))
        _exit(2);
      _exit(data == 12 ? WEXITSTATUS(st) + 1 : 3);
    }
    if (waitpid(pid, &st, 0) != pid || !WIFEXITED(st))
      _exit(4);
    _exit(data == 11 ? WEXITSTATUS(st) + 1 : 5);
  }
  CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st));
  CHECK(WEXITSTATUS(st) == 42 && data == 10);

  /* The code that runs after the fork may itself be new. exit() runs the handlers and writes stdio's buffers. */
  int out[2];
  CHECK(pipe(out) == 0);
  printf("parent\n");
  fflush(stdout);
  pid = fork();
  if (pid == 0) {
    dup2(out[1], 1);
    printf("from the child");
    exit(6);
  }
  close(out[1]);
  char text[64] = "";
  CHECK(read(out[0], text, sizeof(text) - 1) == 14 && !strcmp(text, "from the child"));
  CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 6);
  CHECK(waitpid(-1, &st, 0) == -1 && errno == ECHILD);
  puts("fork-copy: ok");
  return 0;
}
