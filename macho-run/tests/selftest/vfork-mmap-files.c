// The child of a vfork maps one file while a thread of the parent maps another: each gets its own.
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#define SIZE (32 << 10)

static int xfd, yfd;
static volatile int stop, wrong;

static int make(const char *path, char byte) {
  static char buf[SIZE];
  for (size_t i = 0; i < sizeof buf; i++)
    buf[i] = byte;
  int fd = open(path, O_CREAT | O_TRUNC | O_RDWR, 0600);
  if (fd < 0 || write(fd, buf, sizeof buf) != (ssize_t)sizeof buf)
    return -1;
  unlink(path);
  return fd;
}

static int maps(int fd, char byte) {
  char *p = mmap(0, SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);
  if (p == MAP_FAILED)
    return 0;
  int ok = p[0] == byte && p[SIZE - 1] == byte;
  munmap(p, SIZE);
  return ok;
}

static void *mapper(void *arg) {
  while (!stop)
    if (!maps(xfd, 'x'))
      wrong = 1;
  return arg;
}

int main(void) {
  alarm(20);
  xfd = make("vfork-mmap-files.x", 'x');
  yfd = make("vfork-mmap-files.y", 'y');
  pthread_t t;
  if (xfd < 0 || yfd < 0 || pthread_create(&t, 0, mapper, 0))
    return 2;
  int bad = 0;
  for (int i = 0; i < 20 && !bad; i++) {
    pid_t pid = vfork();
    if (pid == 0) {
      for (int k = 0; k < 5; k++)
        if (!maps(yfd, 'y'))
          _exit(1);
      _exit(0);
    }
    int status;
    if (pid < 0 || waitpid(pid, &status, 0) != pid)
      return 2;
    bad = !WIFEXITED(status) || WEXITSTATUS(status);
  }
  stop = 1;
  pthread_join(t, 0);
  printf("vfork-mmap-files: child %s, parent %s\n", bad ? "wrong" : "ok", wrong ? "wrong" : "ok");
  return bad || wrong;
}
