// A jump into memory without execute permission: on arm64 the handler finds an instruction abort in __esr and SIGBUS with
// si_code 1, as on macOS,
// also for a private mapping of a large file, which the loader copies only where it is written. Other architectures
// report no such difference.
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <unistd.h>

#ifdef __aarch64__
static sigjmp_buf env;
static unsigned class;
static int writes, at_target, code;
static char *target;

static void on_fault(int sig, siginfo_t *info, void *context) {
  ucontext_t *uc = context;
  class = uc->uc_mcontext->__es.__esr >> 26;
  code = info->si_code;
  writes = !!(uc->uc_mcontext->__es.__esr & 0x40);
  at_target = (char *)info->si_addr == target && (char *)uc->uc_mcontext->__es.__far == target;
  siglongjmp(env, sig);
}

static int fails;

static void jump(const char *what, char *p) {
  target = p;
  class = 0;

  const int sig = sigsetjmp(env, 1);

  if (!sig) {
    ((void (*)(void))p)();
    fprintf(stderr, "exec-fault: %s: returned\n", what);
    fails++;
  } else if (class != 0x20 || writes || !at_target || sig != SIGBUS || code != 1) {
    fprintf(stderr, "exec-fault: %s: class %#x, write %d, address %d, signal %d, si_code %d\n", what, class, writes,
            at_target, sig, code);
    fails++;
  }
}
#endif

int main(void) {
#ifdef __aarch64__
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = on_fault;
  sa.sa_flags = SA_SIGINFO;
  sigaction(SIGSEGV, &sa, 0);
  sigaction(SIGBUS, &sa, 0);

  const unsigned ret = 0xd65f03c0;
  const size_t size = 2 << 20;
  char *p = mmap(0, 16384, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  memcpy(p, &ret, sizeof ret);
  jump("written memory", p);

  int fd = open("exec-fault.bin", O_RDWR | O_CREAT | O_TRUNC, 0600);
  char *buf = calloc(1, size);
  memcpy(buf, &ret, sizeof ret);
  memcpy(buf + size / 2, &ret, sizeof ret);

  if (fd < 0 || write(fd, buf, size) != (ssize_t)size)
    return 2;

  char *readable = mmap(0, size, PROT_READ, MAP_PRIVATE, fd, 0);
  char *writable = mmap(0, size, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);
  unlink("exec-fault.bin");

  if (readable == MAP_FAILED || writable == MAP_FAILED)
    return 2;

  jump("a file, readable", readable);
  jump("a file, writable", writable);
  writable[size / 2 + 4] = 1;
  jump("a file, written", writable + size / 2);

  if (fails)
    return 1;
#endif
  puts("exec-fault: ok");
  return 0;
}
