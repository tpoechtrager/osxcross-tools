// vfork: the child changes its descriptors, signals and memory and starts a program or ends, and the parent goes on
// unchanged. The checks marked "emulator" are not the behavior of macOS 26, where vfork copies the memory and the parent
// does not wait: --native shares the memory until the child calls exec or ends.
// The variable EXPECT names the mode: "real" (--native), "green" (--native --green-threads, which shares only while the
// program has one thread), "copy". Without it, as on a Mac, the checks of the emulator are left out.
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

extern char** environ;

#define CHECK(x)                                                            \
  do {                                                                      \
    if (!(x)) {                                                             \
      printf("line %d: %s (errno %d)\n", __LINE__, #x, errno);              \
      exit(1);                                                              \
    }                                                                       \
  } while (0)

static char* self;
static const char* expect;
static int threads; /* the program has more than one */
static volatile int value;
static char* volatile text;
static volatile int stop;

/* 1: the memory is shared, 0: copied, -1: unknown */
static int shares(void) {
  if (!expect)
    return -1;
  return !strcmp(expect, "real") || (!strcmp(expect, "green") && !threads);
}

/* emulator: V is what the child has written when the memory is shared, else the old value. */
#define CHECK_SHARED(v, child, old) CHECK(shares() < 0 || (v) == (shares() ? (child) : (old)))

static int reap(pid_t pid) {
  int st = -1;
  pid_t r;
  while ((r = waitpid(pid, &st, 0)) < 0 && errno == EINTR)
    ;
  CHECK(r == pid);
  return st;
}

#define CHECK_EXIT(pid, code)                          \
  do {                                                 \
    int st_ = reap(pid);                               \
    CHECK(WIFEXITED(st_) && WEXITSTATUS(st_) == code); \
  } while (0)

static double now(void) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return tv.tv_sec + tv.tv_usec / 1e6;
}

static void nap(int ms) {
  usleep(ms * 1000);
}

/* Until a signal ends the process, or the parent has ended. Not a sleep: with green threads and Unicorn the clock jumps
   to its end when no other thread runs, and the process would exit before the signal. P: a pipe that the parent keeps. */
static void wait_for_kill(const int* p) {
  char c;
  close(p[1]);
  while (read(p[0], &c, 1) < 0 && errno == EINTR)
    ;
}

/* The program itself with the arguments A and B. */
static void start(const char* a, const char* b) {
  char* args[] = {self, (char*)a, (char*)b, NULL};
  execve(self, args, environ);
}

__attribute__((noinline)) static int clobber(int depth) {
  volatile char room[2048];
  memset((void*)room, 0x5a, sizeof room);
  return depth ? clobber(depth - 1) + room[depth] : room[0];
}

static void sharing(void) {
  value = 1;
  double t = now();
  pid_t pid = vfork();
  if (pid == 0) {
    value = 2;
    nap(150);
    _exit(5);
  }
  CHECK(pid > 0);
  CHECK_SHARED(value, 2, 1);
  /* emulator: the parent waits. With green threads the clock of the child has skipped the time. */
  CHECK(!expect || strcmp(expect, "real") || now() - t > 0.14);
  CHECK_EXIT(pid, 5);
}

/* The child runs on the stack of the parent and overwrites what is below the caller of vfork. */
__attribute__((noinline)) static long stack(long a, long b, long c, long d) {
  long e = a * 3, f = b * 5, g = c * 7, h = d * 11;
  double x = (double)a / 7;
  pid_t pid = vfork();
  if (pid == 0)
    _exit(clobber(8) ? 6 : 7);
  CHECK(pid > 0);
  CHECK_EXIT(pid, 6);
  CHECK(x == (double)a / 7);
  return a + b + c + d + e + f + g + h;
}

static volatile int handled;
static void on_signal(int s) {
  handled = s;
}
static void on_signal_child(int s) {
  handled = -s;
}

static void private_state(void) {
  int p[2], fd = open("/dev/null", O_RDWR);
  char cwd[1024], cwd2[1024];
  struct stat st, st2;
  sigset_t set, old;
  struct rlimit rl, rl2;
  CHECK(fd >= 0 && pipe(p) == 0 && getcwd(cwd, sizeof cwd) && fstat(1, &st) == 0);
  CHECK(signal(SIGUSR1, on_signal) != SIG_ERR && getrlimit(RLIMIT_NOFILE, &rl) == 0);
  sigemptyset(&set);
  sigaddset(&set, SIGUSR2);
  CHECK(sigprocmask(SIG_SETMASK, &set, NULL) == 0);
  pid_t pgid = getpgid(0), sid = getsid(0);

  pid_t pid = vfork();
  if (pid == 0) {
    int bad = 0;
    struct rlimit less = rl;
    less.rlim_cur = 64;
    bad |= dup2(p[1], 1) != 1;
    bad |= (close(p[0]) || close(fd)) << 1;
    bad |= (chdir("/") != 0) << 2;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    bad |= (sigprocmask(SIG_SETMASK, &set, NULL) != 0) << 3;
    signal(SIGUSR1, on_signal_child);
    signal(SIGTERM, SIG_IGN);
    bad |= (setpgid(0, 0) != 0) << 4;
    bad |= (setrlimit(RLIMIT_NOFILE, &less) != 0) << 5;
    bad |= (write(1, "hello", 5) != 5) << 6;
    _exit(bad);
  }
  CHECK(pid > 0);
  CHECK_EXIT(pid, 0);

  char buf[16] = "";
  CHECK(read(p[0], buf, sizeof buf) == 5 && !memcmp(buf, "hello", 5));
  CHECK(fstat(1, &st2) == 0 && st.st_ino == st2.st_ino && st.st_dev == st2.st_dev);
  CHECK(write(fd, "x", 1) == 1 && write(p[1], "y", 1) == 1);
  CHECK(getcwd(cwd2, sizeof cwd2) && !strcmp(cwd, cwd2));
  CHECK(getpgid(0) == pgid && getsid(0) == sid);
  CHECK(getrlimit(RLIMIT_NOFILE, &rl2) == 0 && rl2.rlim_cur == rl.rlim_cur);
  CHECK(sigprocmask(SIG_SETMASK, NULL, &old) == 0 && sigismember(&old, SIGUSR2) == 1 && !sigismember(&old, SIGUSR1));
  handled = 0;
  raise(SIGUSR1);
  CHECK(handled == SIGUSR1);
  struct sigaction sa;
  CHECK(sigaction(SIGTERM, NULL, &sa) == 0 && sa.sa_handler == SIG_DFL);
  close(fd);
  close(p[0]);
  close(p[1]);

  /* a session of its own; a handler that runs in the child */
  handled = 0;
  pid = vfork();
  if (pid == 0) {
    int ok = setsid() == getpid();
    raise(SIGUSR1);
    _exit(ok && handled == SIGUSR1 ? 0 : 1);
  }
  CHECK_EXIT(pid, 0);
  CHECK_SHARED(handled, SIGUSR1, 0);
  signal(SIGUSR1, SIG_DFL);
  sigemptyset(&set);
  sigprocmask(SIG_SETMASK, &set, NULL);
}

static void programs(void) {
  int p[2], e;
  char buf[64] = "";
  CHECK(pipe(p) == 0);
  pid_t pid = vfork();
  if (pid == 0) {
    dup2(p[1], 1);
    close(p[0]);
    close(p[1]);
    start("say", "from exec");
    _exit(126);
  }
  CHECK(pid > 0);
  close(p[1]);
  size_t n = 0;
  for (ssize_t r; (r = read(p[0], buf + n, sizeof buf - n)) > 0;)
    n += (size_t)r;
  CHECK(n == 9 && !memcmp(buf, "from exec", 9));
  close(p[0]);
  CHECK_EXIT(pid, 0);

  /* exec releases the parent, not the end of the program */
  char number[8];
  CHECK(pipe(p) == 0);
  snprintf(number, sizeof number, "%d", p[0]);
  pid = vfork();
  if (pid == 0) {
    close(p[1]);
    start("read", number);
    _exit(126);
  }
  CHECK(pid > 0);
  kill(pid, SIGKILL);
  int st = reap(pid);
  close(p[0]);
  close(p[1]);
  CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGKILL);

  /* exec fails twice and returns to the child */
  value = 0;
  pid = vfork();
  if (pid == 0) {
    char* args[] = {"none", NULL};
    execve("/nonexistent/program", args, environ);
    e = errno;
    execve("/", args, environ);
    value = e;
    _exit(e == ENOENT && errno == EACCES ? 127 : 1);
  }
  CHECK_EXIT(pid, 127);
  CHECK_SHARED(value, ENOENT, 0);

  /* posix_spawn in the child */
  pid = vfork();
  if (pid == 0) {
    char* args[] = {self, "exit", "7", NULL};
    pid_t sub;
    int s = 0;
    if (posix_spawn(&sub, self, NULL, NULL, args, environ) || waitpid(sub, &s, 0) != sub)
      _exit(1);
    _exit(WIFEXITED(s) ? WEXITSTATUS(s) : 2);
  }
  CHECK_EXIT(pid, 7);
}

static void deaths(void) {
  const int signals[] = {SIGKILL, SIGTERM, SIGABRT};
  for (int i = 0; i < 3; i++) {
    pid_t pid = vfork();
    if (pid == 0) {
      kill(getpid(), signals[i]);
      for (;;)
        pause();
    }
    CHECK(pid > 0);
    int st = reap(pid);
    CHECK(WIFSIGNALED(st) && WTERMSIG(st) == signals[i]);
  }
}

/* Memory that the child maps or allocates belongs to the parent, and the other way round. */
static void memory(void) {
  const size_t size = 3 << 20;
  text = NULL;
  value = 0;
  pid_t pid = vfork();
  if (pid == 0) {
    char* m = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    char* h = malloc(size);
    char* s = strdup("small");
    if (m == MAP_FAILED || !h || !s)
      _exit(1);
    memset(m, 'm', size);
    memset(h, 'h', size);
    char* bad = mmap(NULL, 4096, PROT_READ, MAP_PRIVATE, 12345, 0);
    if (bad != MAP_FAILED || errno != EBADF)
      _exit(2);
    text = m;
    *(char**)m = h;
    ((char**)m)[1] = s;
    _exit(0);
  }
  CHECK_EXIT(pid, 0);
  if (shares() == 1) { /* emulator */
    char *m = text, *h = *(char**)m, *s = ((char**)m)[1];
    CHECK(m && m[size - 1] == 'm' && h[0] == 'h' && h[size - 1] == 'h' && !strcmp(s, "small"));
    CHECK(mprotect(m, size, PROT_READ | PROT_WRITE) == 0);
    memset(m, 1, size);
    free(h);
    free(s);
    CHECK(munmap(m, size) == 0);
  } else if (shares() == 0) {
    CHECK(!text);
  }

  /* a file that only the child has open; memory that it unmaps, protects and maps again */
  char name[] = "/tmp/mrun-vfork-XXXXXX";
  int fd = mkstemp(name);
  size_t page = (size_t)getpagesize();
  CHECK(fd >= 0 && ftruncate(fd, (off_t)page) == 0 && pwrite(fd, "file", 4, 0) == 4);
  close(fd);
  char* m = mmap(NULL, 4 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  char* shared = mmap(NULL, page, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
  CHECK(m != MAP_FAILED && shared != MAP_FAILED);
  memset(m, 'p', 4 * page);
  text = NULL;
  pid = vfork();
  if (pid == 0) {
    int f = open(name, O_RDWR);
    char* w = mmap(NULL, page, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0);
    char* r = mmap(NULL, page, PROT_READ, MAP_PRIVATE, f, 0);
    if (f < 0 || w == MAP_FAILED || r == MAP_FAILED || memcmp(w, "file", 4) || memcmp(r, "file", 4))
      _exit(1);
    memcpy(w, "FILE", 4);
    close(f);
    if (mprotect(m, page, PROT_READ) || munmap(m + page, page))
      _exit(2);
    char* again = mmap(m + page, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
    if (again != m + page || *again || m[0] != 'p' || m[2 * page] != 'p')
      _exit(3);
    *again = 'n';
    strcpy(shared, "all");
    text = w;
    _exit(0);
  }
  CHECK_EXIT(pid, 0);
  char buf[5] = "";
  fd = open(name, O_RDONLY);
  CHECK(read(fd, buf, 4) == 4 && !strcmp(buf, "FILE") && !strcmp(shared, "all"));
  close(fd);
  unlink(name);
  CHECK(m[0] == 'p' && m[2 * page] == 'p');
  CHECK_SHARED(m[page], 'n', 'p');
  if (shares() == 1) /* emulator */
    CHECK(!memcmp(text, "FILE", 4) && munmap(text, page) == 0);
  CHECK(mprotect(m, page, PROT_READ | PROT_WRITE) == 0);
  memset(m, 'q', 4 * page);
  munmap(m, 4 * page);
  munmap(shared, page);
}

/* fork and vfork in the child: that child gets a copy, and may use its memory freely. */
static void nested(void) {
  value = 10;
  pid_t pid = vfork();
  if (pid == 0) {
    value = 11;
    pid_t sub = fork();
    if (sub == 0) {
      char* h = malloc(1 << 20);
      if (!h || value != 11)
        _exit(1);
      memset(h, 1, 1 << 20);
      free(h);
      value = 12;
      nap(20);
      _exit(value);
    }
    int st;
    if (sub < 0 || waitpid(sub, &st, 0) != sub || !WIFEXITED(st) || WEXITSTATUS(st) != 12 || value != 11)
      _exit(2);
    sub = vfork();
    if (sub == 0) {
      start("exit", "13");
      _exit(3);
    }
    if (sub < 0 || waitpid(sub, &st, 0) != sub || !WIFEXITED(st))
      _exit(4);
    _exit(WEXITSTATUS(st));
  }
  CHECK_EXIT(pid, 13);
  CHECK_SHARED(value, 11, 10);

  /* the grandchild outlives the child */
  int p[2];
  char c = 0;
  CHECK(pipe(p) == 0);
  pid = vfork();
  if (pid == 0) {
    pid_t sub = fork();
    if (sub == 0) {
      nap(50);
      char* m = mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
      m[5] = 'g';
      write(p[1], m + 5, 1);
      _exit(0);
    }
    _exit(sub < 0);
  }
  CHECK_EXIT(pid, 0);
  close(p[1]);
  CHECK(read(p[0], &c, 1) == 1 && c == 'g' && read(p[0], &c, 1) == 0);
  close(p[0]);
}

static volatile unsigned ticks;
static void* counter(void* arg) {
  while (!stop) {
    __sync_fetch_and_add(&ticks, 1);
    usleep(500);
  }
  return arg;
}

/* The other threads of the parent run while the child does. */
static void others_run(void) {
  unsigned from = ticks;
  pid_t pid = vfork();
  if (pid == 0) {
    /* emulator: the child sees the counter; on a busy host it takes a while */
    for (int i = 0; shares() == 1 && ticks - from < 5; i++) {
      if (i == 3000)
        _exit(1);
      nap(10);
    }
    _exit(0);
  }
  CHECK_EXIT(pid, 0);
}

static volatile pid_t victim;
static void* killer(void* arg) {
  while (!victim)
    usleep(500);
  kill(victim, SIGKILL);
  return arg;
}

/* Another thread of the parent kills the child: the waiting thread goes on. */
static void killed_by_thread(void) {
  pthread_t t;
  int p[2];
  victim = 0;
  CHECK(pipe(p) == 0 && pthread_create(&t, NULL, killer, NULL) == 0);
  pid_t pid = vfork();
  if (pid == 0) {
    victim = getpid(); /* reaches the thread only in shared memory */
    wait_for_kill(p);
    _exit(1);
  }
  CHECK(pid > 0);
  victim = pid;
  int st = reap(pid);
  CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGKILL);
  close(p[0]);
  close(p[1]);
  pthread_join(t, NULL);
}

static volatile int want;
static void* mapper(void* arg) {
  while (!want)
    usleep(500);
  for (int i = 0; i < 20; i++) {
    char* m = mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    m[70000] = 'M';
    text = m;
    while (text)
      usleep(100);
    munmap(m, 1 << 20);
  }
  return arg;
}

/* emulator: another thread of the parent maps memory, and the child uses it. */
static void mapped_by_thread(void) {
  pthread_t t;
  if (shares() != 1)
    return;
  want = 0;
  text = NULL;
  CHECK(pthread_create(&t, NULL, mapper, NULL) == 0);
  pid_t pid = vfork();
  if (pid == 0) {
    want = 1;
    for (int i = 0; i < 20; i++) {
      char* m;
      while (!(m = text))
        ;
      if (m[70000] != 'M')
        _exit(1);
      m[70001] = 'C';
      text = NULL;
    }
    _exit(0);
  }
  CHECK_EXIT(pid, 0);
  pthread_join(t, NULL);
}

/* The child changes mappings and hands the address to a thread of the parent that waits for it without a system call: the
   change must be in the parent by then. */
static char* given;
static int wrong;
static void* user(void* arg) {
  char* m;
  for (;;) {
    while (!(m = __atomic_load_n(&given, __ATOMIC_ACQUIRE)))
      ;
    if (m == MAP_FAILED)
      return arg;
    if (!wrong && m[70000] != 'C')
      wrong = m[0];
    m[70001] = 'P';
    __atomic_store_n(&given, NULL, __ATOMIC_RELEASE);
  }
}

/* The byte at M names the step in a failure. */
static void give(char* m, char step) {
  m[0] = step;
  m[70000] = 'C';
  __atomic_store_n(&given, m, __ATOMIC_RELEASE);
  while (__atomic_load_n(&given, __ATOMIC_ACQUIRE))
    ;
  if (m[70001] != 'P')
    _exit(10 + step);
}

static void mapped_by_child(void) {
  enum { Size = 2 << 20, Rounds = 200 };
  pthread_t t;
  char name[] = "/tmp/vfork-mapped-XXXXXX";
  int fd = mkstemp(name);
  if (shares() != 1) {
    close(fd);
    unlink(name);
    return;
  }
  CHECK(fd >= 0 && unlink(name) == 0);
  for (int i = 0; i < Size; i += 1 << 16) {
    static char x[1 << 16];
    memset(x, 'F', sizeof x);
    CHECK(write(fd, x, sizeof x) == sizeof x);
  }
  given = NULL;
  CHECK(pthread_create(&t, NULL, user, NULL) == 0);
  pid_t pid = vfork();
  if (pid == 0) {
    for (int i = 0; i < Rounds; i++) {
      char* m = mmap(NULL, Size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
      if (m == MAP_FAILED)
        _exit(1);
      give(m, 1);
      if (mmap(m, Size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) != m || m[70000])
        _exit(2);
      give(m, 2);
      if (mprotect(m, Size, PROT_NONE) || mprotect(m, Size, PROT_READ | PROT_WRITE))
        _exit(3);
      give(m, 3);
      munmap(m, Size);
      m = mmap(NULL, Size, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);
      if (m == MAP_FAILED || m[70000] != 'F')
        _exit(4);
      give(m, 4); /* the first write gives the program a copy of the pages */
      munmap(m, Size);
    }
    _exit(0);
  }
  CHECK_EXIT(pid, 0);
  __atomic_store_n(&given, MAP_FAILED, __ATOMIC_RELEASE);
  pthread_join(t, NULL);
  CHECK(wrong == 0);
  close(fd);
}

static void* volatile handed[64];
static int both;

/* Allocates blocks filled with V and frees those that the other side has left in HANDED. Returns how many came from the
   other side, -1 when a block was damaged. */
static int exchange(int v, int rounds) {
  int others = 0;
  for (int i = 0; i < rounds; i++) {
    size_t n = 16 + (size_t)(i * 37 % 1200);
    char* p = malloc(n);
    memset(p, v, n);
    *(unsigned short*)p = (unsigned short)n;
    p = __atomic_exchange_n(&handed[i % 64], p, __ATOMIC_ACQ_REL);
    if (!p)
      continue;
    n = *(unsigned short*)p;
    if (n < 16 || n > 1216 || (p[2] != 'P' && p[2] != 'C'))
      return -1;
    others += p[2] != v;
    for (size_t k = 3; k < n; k++)
      if (p[k] != p[2])
        return -1;
    free(p);
  }
  return others;
}

static void* exchanger(void* arg) {
  while (__atomic_load_n(&both, __ATOMIC_ACQUIRE))
    if (exchange('P', 64) < 0)
      return NULL;
  return arg;
}

/* At least 5000 rounds, with shared memory until 100 blocks came from the parent. */
static int exchange_in_child(void) {
  int others = exchange('C', 5000);
  for (double end = now() + 60; shares() == 1 && others >= 0 && others < 100 && now() < end;) {
    int more = exchange('C', 64);
    others = more < 0 ? -1 : others + more;
    usleep(1000);
  }
  return others >= (shares() == 1 ? 100 : 0);
}

/* The child allocates while another thread of the parent does: with --native, both use the same heap and free the blocks
   of each other. */
static void allocated_by_both(void) {
  pthread_t t;
  void* ok = NULL;
  __atomic_store_n(&both, 1, __ATOMIC_RELEASE);
  CHECK(pthread_create(&t, NULL, exchanger, &both) == 0);
  for (int i = 0; i < 5; i++) {
    pid_t pid = vfork();
    if (pid == 0)
      _exit(!exchange_in_child());
    CHECK(pid > 0);
    CHECK_EXIT(pid, 0);
    CHECK(exchange('P', 500) >= 0);
  }
  __atomic_store_n(&both, 0, __ATOMIC_RELEASE);
  CHECK(pthread_join(t, &ok) == 0 && ok);
  for (int i = 0; i < 64; i++) {
    free(handed[i]);
    handed[i] = NULL;
  }
}

static void* many(void* arg) {
  int id = (int)(long)arg;
  for (int i = 0; i < 6; i++) {
    int code = id * 10 + i;
    char number[8];
    snprintf(number, sizeof number, "%d", code);
    pid_t pid = vfork();
    if (pid == 0) {
      if (i % 3 == 0)
        _exit(code);
      if (i % 3 == 1)
        free(malloc(300000));
      start("exit", number);
      _exit(126);
    }
    CHECK(pid > 0);
    CHECK_EXIT(pid, code);
    free(memset(malloc(200000), id, 200000));
  }
  return NULL;
}

int main(int argc, char** argv) {
  self = argv[0];
  expect = getenv("EXPECT");
  setvbuf(stdout, NULL, _IONBF, 0);

  if (argc == 3) { /* started by one of the tests */
    if (!strcmp(argv[1], "exit"))
      return atoi(argv[2]);
    if (!strcmp(argv[1], "say"))
      return write(1, argv[2], strlen(argv[2])) < 0;
    char c; /* "read" */
    while (read(atoi(argv[2]), &c, 1) < 0 && errno == EINTR)
      ;
    return 0;
  }

  sharing();
  CHECK(stack(1, 2, 3, 4) == 10 + 3 + 10 + 21 + 44);
  private_state();
  programs();
  deaths();
  memory();
  nested();

  pthread_t tick, t[6];
  threads = 1;
  CHECK(pthread_create(&tick, NULL, counter, NULL) == 0);
  sharing();
  CHECK(stack(1, 2, 3, 4) == 10 + 3 + 10 + 21 + 44);
  programs();
  deaths();
  memory();
  nested();
  others_run();
  killed_by_thread();
  mapped_by_thread();
  mapped_by_child();
  allocated_by_both();
  for (long i = 0; i < 6; i++)
    CHECK(pthread_create(&t[i], NULL, many, (void*)(i + 1)) == 0);
  for (int i = 0; i < 6; i++)
    pthread_join(t[i], NULL);
  stop = 1;
  pthread_join(tick, NULL);

  int st;
  CHECK(waitpid(-1, &st, 0) == -1 && errno == ECHILD);
  puts("vfork: ok");
  return 0;
}
