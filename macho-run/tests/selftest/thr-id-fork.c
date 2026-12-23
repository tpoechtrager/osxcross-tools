/* The thread id of the only thread of a child differs from that of the parent's main thread, and both stay positive
   in an int: sanitizer reports print them as one. */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

/* The low 32 bits are a small number, not one made of the process id. */
static int fits(uint64_t id) {
  return (uint32_t)id > 0 && (uint32_t)id < 0x100000;
}

int main(void) {
  uint64_t parent = 0, child = 0;
  int p[2];
  if (pthread_threadid_np(NULL, &parent) || pipe(p))
    return 1;
  pid_t pid = fork();
  if (!pid) {
    pthread_threadid_np(NULL, &child);
    write(p[1], &child, sizeof child);
    _exit(0);
  }
  if (read(p[0], &child, sizeof child) != sizeof child)
    return 1;
  waitpid(pid, 0, 0);
  printf("parent set: %d\nchild set: %d\ndiffer: %d\n", parent != 0, child != 0, parent != child);
  printf("fit in an int: %d %d\n", fits(parent), fits(child));
  return 0;
}
