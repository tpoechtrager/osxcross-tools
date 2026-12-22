/* The thread id of the only thread of a child differs from that of the parent's main thread. */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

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
  return 0;
}
