// The child of a vfork maps files privately while it shares the memory of the parent, then forks. The mappings of the new
// process keep what the files held when it cuts them.
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#define SMALL (64 << 10)
#define LARGE (2 << 20)

static const char *smallPath = "vfork-fork-maps.small", *largePath = "vfork-fork-maps.large";

static int make(const char *path, size_t size, char byte) {
  static char buf[64 << 10];
  for (size_t i = 0; i < sizeof buf; i++)
    buf[i] = byte;
  int fd = open(path, O_CREAT | O_TRUNC | O_WRONLY, 0600);
  if (fd < 0)
    return -1;
  for (size_t n = 0; n < size; n += sizeof buf)
    if (write(fd, buf, sizeof buf) != (ssize_t)sizeof buf)
      return -1;
  close(fd);
  return 0;
}

// In the grandchild: 0 when the mappings keep their contents.
static int cutAndRead(const char *small, char *large) {
  if (large[LARGE - 1] != 'l')
    return 1;
  large[0] = 'w';
  if (truncate(smallPath, 0) || truncate(largePath, 0))
    return 2;
  for (size_t i = 0; i < SMALL; i += 4096)
    if (small[i] != 's')
      return 3;
  if (large[0] != 'w')
    return 4;
  for (size_t i = 4096; i < LARGE; i += 4096)
    if (large[i] != 'l')
      return 5;
  return 0;
}

int main(void) {
  alarm(20);
  if (make(smallPath, SMALL, 's') || make(largePath, LARGE, 'l'))
    return 2;
  int sfd = open(smallPath, O_RDONLY), lfd = open(largePath, O_RDONLY);
  if (sfd < 0 || lfd < 0)
    return 2;

  pid_t pid = vfork();
  if (pid == 0) {
    const char *small = mmap(0, SMALL, PROT_READ, MAP_PRIVATE, sfd, 0);
    char *large = mmap(0, LARGE, PROT_READ | PROT_WRITE, MAP_PRIVATE, lfd, 0);
    if (small == MAP_FAILED || large == MAP_FAILED)
      _exit(20);
    pid_t inner = fork();
    if (inner == 0)
      _exit(cutAndRead(small, large));
    int status;
    if (inner < 0 || waitpid(inner, &status, 0) != inner)
      _exit(21);
    _exit(WIFEXITED(status) ? WEXITSTATUS(status) : 100 + WTERMSIG(status));
  }

  int status;
  if (pid < 0 || waitpid(pid, &status, 0) != pid)
    return 2;
  unlink(smallPath);
  unlink(largePath);
  int r = WIFEXITED(status) ? WEXITSTATUS(status) : 100 + WTERMSIG(status);
  printf("vfork-fork-maps: %d\n", r);
  return r;
}
