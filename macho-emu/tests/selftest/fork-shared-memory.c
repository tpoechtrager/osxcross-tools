/* MAP_SHARED memory after fork: parent and child see each other's writes, in anonymous memory and in a file. MAP_PRIVATE
 * memory is a copy. Exits with 0, or 1 after a message; macOS 26 passes it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

static int bad;

static void check(int ok, const char* what) {
  if (!ok) {
    printf("FAIL %s\n", what);
    bad = 1;
  }
}

int main(void) {
  size_t pg = (size_t)getpagesize(), size = 8 * pg;
  int go[2], done[2], st;
  char c, name[] = "/tmp/fork-shared-XXXXXX";
  int fd = mkstemp(name);

  unlink(name);
  check(fd >= 0 && ftruncate(fd, (off_t)size) == 0, "file");

  volatile char* a = mmap(0, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
  volatile char* f = mmap(0, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  volatile char* p = mmap(0, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);

  check(a != MAP_FAILED && f != MAP_FAILED && p != MAP_FAILED, "mmap");
  a[0] = f[0] = p[0] = 1;

  /* A part that was split off by mprotect stays shared. */
  check(mprotect((void*)(a + 2 * pg), pg, PROT_READ) == 0 && mprotect((void*)(a + 2 * pg), pg, PROT_READ | PROT_WRITE) == 0,
        "mprotect");
  pipe(go);
  pipe(done);

  pid_t pid = fork();

  if (pid == 0) {
    check(a[0] == 1 && f[0] == 1 && p[0] == 1, "contents in the child");
    a[1] = f[1] = p[1] = 2;
    a[2 * pg] = 3;
    a[5 * pg] = 4;
    write(done[1], "x", 1);
    read(go[0], &c, 1);
    check(a[2] == 5 && f[2] == 5, "writes of the parent");
    check(p[2] == 0, "private memory of the parent");
    munmap((void*)a, size); /* the parent keeps its pages */
    fflush(stdout);
    _exit(bad);
  }

  read(done[0], &c, 1);
  check(a[1] == 2 && f[1] == 2, "writes of the child");
  check(a[2 * pg] == 3 && a[5 * pg] == 4, "writes of the child to other pages");
  check(p[1] == 0, "private memory of the child");
  pread(fd, &c, 1, 1);
  check(c == 2, "the file");
  a[2] = f[2] = p[2] = 5;
  write(go[1], "x", 1);
  check(waitpid(pid, &st, 0) == pid && st == 0, "exit status");
  check(a[0] == 1 && a[1] == 2 && a[5 * pg] == 4, "contents after the child ended");

  /* Shared between two children, and with a grandchild. */
  for (int i = 0; i < 2; i++) {
    if ((pid = fork()) == 0) {
      a[10 + i] = (char)(20 + i);
      if (i == 1) {
        if (fork() == 0) {
          a[12] = 22;
          _exit(0);
        }
        wait(0);
      }
      _exit(0);
    }
    waitpid(pid, 0, 0);
  }
  check(a[10] == 20 && a[11] == 21 && a[12] == 22, "two children and a grandchild");
  puts(bad ? "failed" : "ok");
  return bad;
}
