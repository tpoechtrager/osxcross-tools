/* The fcntl locks of a process stay when it maps the file (SQLite locks and maps its -shm file), unmaps it, or starts
   a program whose file action opens a FIFO. Another process asks for the lock after each step. */
#include <fcntl.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
// Declared here: the iOS 4.2 SDK has no spawn.h.
typedef void* posix_spawn_file_actions_t;
int posix_spawn(int*, const char*, const posix_spawn_file_actions_t*, void* const*, char* const[], char* const[]);
int posix_spawn_file_actions_init(posix_spawn_file_actions_t*);
int posix_spawn_file_actions_addopen(posix_spawn_file_actions_t*, int, const char*, int, mode_t);
extern char** environ;

static const char* path = "mmap-lock.tmp";

static int held(void) {
  int st;
  pid_t p = fork();

  if (!p) {
    struct flock l = {0};
    int f = open(path, O_RDWR);
    l.l_type = F_WRLCK;
    l.l_whence = SEEK_SET;
    l.l_len = 1;
    _exit(fcntl(f, F_SETLK, &l) != 0);
  }

  return p > 0 && waitpid(p, &st, 0) == p && WIFEXITED(st) && WEXITSTATUS(st) == 1;
}

int main(void) {
  struct flock l = {0};
  int fd = open(path, O_RDWR | O_CREAT, 0600);

  if (fd < 0 || ftruncate(fd, 65536))
    return 1;

  l.l_type = F_WRLCK;
  l.l_whence = SEEK_SET;
  l.l_len = 1;

  if (fcntl(fd, F_SETLK, &l) || !held())
    return 2;

  void* m = mmap(0, 65536, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);

  if (m == MAP_FAILED || !held())
    return 3;

  void* r = mmap(0, 65536, PROT_READ, MAP_SHARED, fd, 0);

  if (r == MAP_FAILED || !held() || munmap(m, 65536) || munmap(r, 65536) || !held())
    return 4;

  unlink("mmap-lock.fifo");

  if (mkfifo("mmap-lock.fifo", 0600))
    return 5;

  int rd = open("mmap-lock.fifo", O_RDONLY | O_NONBLOCK);
  posix_spawn_file_actions_t fa;
  pid_t pid;
  int st;
  char* argv[] = {"sh", "-c", ":", 0};

  if (rd < 0 || posix_spawn_file_actions_init(&fa) ||
      posix_spawn_file_actions_addopen(&fa, 5, "mmap-lock.fifo", O_WRONLY, 0) ||
      posix_spawn(&pid, "/bin/sh", &fa, 0, argv, environ) || waitpid(pid, &st, 0) != pid || st)
    return 6;

  if (!held())
    return 7;

  unlink("mmap-lock.fifo");
  unlink(path);
  puts("ok");
  return 0;
}
