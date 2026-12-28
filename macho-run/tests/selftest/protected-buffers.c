// Calls that fill a buffer which the program may not write: EFAULT, and the memory keeps its contents.
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>

static int failed;
static char *page, *next; // of two pages: only the first one is ever writable
static size_t size;

static void check(const char* what, long r, const char* front) {
  const int e = errno;

  if (r != -1 || e != EFAULT) {
    printf("%s: result %ld, errno %d\n", what, r, e);
    failed = 1;
  }

  if (front && memcmp(front, "xxxxxxxx", 8) != 0) {
    printf("%s: changes the front\n", what);
    failed = 1;
  }
}

static int lowestFree(void) {
  int fd = dup(0);
  close(fd);
  return fd;
}

// A message with a descriptor. Those that recvmsg has received are closed when it fails.
static void descriptors(const char* mode, int* s, char* p, int protectedData) {
  char data[4], own[64];
  struct iovec out = {"abcd", 4}, in = {protectedData ? p : data, 4};
  union {
    struct cmsghdr h;
    char space[64];
  } c = {{CMSG_LEN(sizeof(int)), SOL_SOCKET, SCM_RIGHTS}};
  struct msghdr m = {.msg_iov = &out, .msg_iovlen = 1, .msg_control = &c, .msg_controllen = CMSG_SPACE(sizeof(int))};
  char what[64];
  const int before = lowestFree();
  int zero = 0;

  memcpy(CMSG_DATA(&c.h), &zero, sizeof zero);
  if (sendmsg(s[1], &m, 0) != 4) {
    perror("sendmsg");
    failed = 1;
    return;
  }

  m = (struct msghdr){.msg_iov = &in, .msg_iovlen = 1, .msg_control = protectedData ? own : p, .msg_controllen = 64};
  snprintf(what, sizeof what, "%s: recvmsg, %s", mode, protectedData ? "data" : "control");
  errno = 0;
  check(what, recvmsg(s[0], &m, 0), NULL);

  if (lowestFree() != before) {
    printf("%s: a descriptor stays open\n", what);
    failed = 1;
  }
}

static volatile sig_atomic_t signals;

static void count(int sig) {
  (void)sig;
  signals++;
}

// Darwin changes the mask and ignores that it cannot store the old one.
static void masks(const char* mode, char* p) {
  sigset_t set, now;

  signal(SIGUSR1, count);
  signals = 0;
  sigemptyset(&set);
  sigaddset(&set, SIGUSR1);
  const int blocked = sigprocmask(SIG_BLOCK, &set, (sigset_t*)p);
  kill(getpid(), SIGUSR1);
  const int early = signals;
  const int unblocked = sigprocmask(SIG_UNBLOCK, &set, (sigset_t*)p);
  const int late = signals;
  sigprocmask(SIG_BLOCK, NULL, &now);

  if (blocked != 0 || early != 0 || unblocked != 0 || late != 1 || sigismember(&now, SIGUSR1)) {
    printf("%s: sigprocmask: results %d %d, signals %d %d\n", mode, blocked, unblocked, early, late);
    failed = 1;
  }
}

// The mappings of a large file that a child of vfork makes: writable pages can be filled, the others not.
static int childCalls(int fd, int data) {
  const size_t n = 2 << 20;
  char* w = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);
  char* r = mmap(NULL, n, PROT_READ, MAP_PRIVATE, fd, 0);

  if (w == MAP_FAILED || r == MAP_FAILED)
    return 1;
  if (pread(data, w + 5 * size + 1, 16, 0) != 16 || memcmp(w + 5 * size, "\0" "0123456789012345", 18) != 0)
    return 2;
  if (pread(data, r + 5 * size, 16, 0) != -1 || errno != EFAULT || r[5 * size] != 0)
    return 3;
  if (mprotect(r, n, PROT_READ | PROT_WRITE) != 0 || pread(data, r + 5 * size, 16, 0) != 16)
    return 4;
  if (mprotect(w, n, PROT_READ) != 0 || pread(data, w + 5 * size, 16, 4) != -1 || errno != EFAULT ||
      w[5 * size + 1] != '0')
    return 5;
  return munmap(w, n) != 0 || munmap(r, n) != 0 ? 6 : 0;
}

static void child(int data) {
  char name[] = "/tmp/protected-buffers.XXXXXX";
  int fd = mkstemp(name), st = -1;

  unlink(name);
  if (fd < 0 || ftruncate(fd, 2 << 20) != 0) {
    perror("large file");
    exit(1);
  }

#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  pid_t pid = vfork();
  if (pid == 0)
    _exit(childCalls(fd, data));
  if (waitpid(pid, &st, 0) != pid || st != 0) {
    printf("the child of vfork: status %d\n", st);
    failed = 1;
  }
  close(fd);
}

// NEXT has PROT, and PAGE too unless FRONT.
static void calls(const char* mode, int fd, int prot, int front) {
  char what[64];
  char* p = front ? next - 8 : next;
  int fds[2], s[2];

  if (mprotect(next, size, prot) != 0 || (!front && mprotect(page, size, prot) != 0) || pipe(fds) != 0 ||
      socketpair(AF_UNIX, SOCK_STREAM, 0, s) != 0 || write(fds[1], "abcdefghijklmnop", 16) != 16 ||
      write(s[1], "abcdefghijklmnop", 16) != 16) {
    perror("setup");
    exit(1);
  }

#define CALL(name, call) \
  (snprintf(what, sizeof what, "%s: %s", mode, name), errno = 0, check(what, (long)(call), front ? p : NULL))
  lseek(fd, 0, SEEK_SET);
  CALL("read", read(fd, p, 16));
  CALL("pread", pread(fd, p, 16, 4));
  CALL("read of a pipe", read(fds[0], p, 16));
  CALL("recv", recv(s[0], p, 16, 0));

  // The buffers before the protected one are filled.
  char first[8];
  struct iovec v[2] = {{first, 8}, {p, 16}};
  lseek(fd, 0, SEEK_SET);
  CALL("readv", readv(fd, v, 2));
  if (memcmp(first, "01234567", 8) != 0) {
    printf("%s: readv does not fill the first buffer\n", mode);
    failed = 1;
  }
  if (!front) {
    CALL("getentropy", getentropy(p, 16));
    descriptors(mode, s, p, 1);
    descriptors(mode, s, p, 0);
    masks(mode, p);
  }

  // Nothing to write: the protection does not matter.
  lseek(fd, 0, SEEK_END);
  if (read(fd, p, 16) != 0 || pread(fd, p, 0, 0) != 0) {
    printf("%s: a read of nothing fails, errno %d\n", mode, errno);
    failed = 1;
  }

  mprotect(page, 2 * size, PROT_READ | PROT_WRITE);
  for (size_t i = 0; i < size; i++)
    if (next[i] != 'x') {
      printf("%s: byte %zu has changed\n", mode, i);
      failed = 1;
      break;
    }

  memset(page, 'x', 2 * size);
  if (pread(fd, p, 16, 0) != 16 || memcmp(p, "0123456789012345", 16) != 0) {
    printf("%s: pread after it fails\n", mode);
    failed = 1;
  }
  memset(page, 'x', 2 * size);
  close(fds[0]), close(fds[1]), close(s[0]), close(s[1]);
}

int main(void) {
  char name[] = "/tmp/protected-buffers.XXXXXX";
  int fd = mkstemp(name);

  if (fd < 0 || write(fd, "01234567890123456789", 20) != 20)
    return 1;
  unlink(name);
  size = (size_t)getpagesize();
  page = mmap(NULL, 2 * size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  if (page == MAP_FAILED)
    return 1;
  next = page + size;
  memset(page, 'x', 2 * size);

  calls("PROT_READ", fd, PROT_READ, 0);
  calls("PROT_NONE", fd, PROT_NONE, 0);
  calls("the end is PROT_READ", fd, PROT_READ, 1);
  child(fd);
  puts(failed ? "protected-buffers: failed" : "protected-buffers: ok");
  return failed;
}
