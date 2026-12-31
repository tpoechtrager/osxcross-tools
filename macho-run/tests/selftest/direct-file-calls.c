// lseek, read, pread, fstat, open and close, which reach the loader without a system call in native x86_64 programs with
// real threads (EXPECT=direct, see src/native-runner/direct-call.h). A call can also end with a signal handler, changed
// registers or new mappings, or take long: then the rest of it goes the way of the other calls, and it must not run twice.
#include <errno.h>
#include <fcntl.h>
#include <mach/mach.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      fprintf(stderr, "direct-file-calls: line %d: %s (errno %d)\n", __LINE__, #cond, errno); \
      _exit(1);                                                              \
    }                                                                        \
  } while (0)

#define LOAD(v) __atomic_load_n(&(v), __ATOMIC_SEQ_CST)
#define STORE(v, x) __atomic_store_n(&(v), x, __ATOMIC_SEQ_CST)

// The stubs themselves: a signal waits until the program is outside of the C library, so only behind a stub that the
// program calls can a handler run right at the end of the call.
extern long mrun_read(int fd, void* buf, size_t n);
extern off_t mrun_lseek(int fd, off_t offset, int whence);

enum { WORDS = 1 << 19 }; // in the file, each holds its number; 2 MB for mappings()

static int direct;
static char name[64];
static int file;

// The counters of the thread: calls that ended without the socket, and those that were moved to it.
static unsigned counter(int moved) {
#ifdef __x86_64__
  if (direct) {
    const char* mask;

    __asm__("movq %%gs:-8, %0" : "=r"(mask));
    return *(const volatile unsigned*)(mask - 16 + (moved ? 468 : 464));
  }
#endif
  (void)moved;
  return 0;
}

static void results(void) {
  struct stat st;
  uint32_t w[4];
  unsigned before = counter(0);

  for (uint32_t i = 0; i < 2000; i++) {
    int fd = open(name, O_RDONLY);

    CHECK(fd > 2 && fd != file);
    CHECK(lseek(fd, i * 4, SEEK_SET) == i * 4);
    CHECK(read(fd, w, 8) == 8 && w[0] == i && w[1] == i + 1);
    CHECK(pread(fd, w, 16, (WORDS - 2) * 4) == 8 && w[0] == WORDS - 2);
    CHECK(lseek(fd, 0, SEEK_CUR) == i * 4 + 8);
    CHECK(fstat(fd, &st) == 0 && st.st_size == WORDS * 4);
    CHECK(close(fd) == 0);
    CHECK(close(fd) == -1 && errno == EBADF);
    CHECK(read(fd, w, 4) == -1 && errno == EBADF);
  }

  CHECK(lseek(file, 5000000000, SEEK_SET) == 5000000000 && lseek(file, 0, SEEK_SET) == 0); // a result of 64 bits
  CHECK(open("/no/such/file", O_RDONLY) == -1 && errno == ENOENT);
  // On a busy computer the loader sleeps or is late now and then.
  CHECK(!direct || counter(0) - before > 1000);
}

// ---- A handler at the end of a call ----

static int handled; // atomic: writes_late() reads it in another thread
static int other;
// The thread is in mrun_read, and the value of counter(1) before it. at_end: handlers that ran as the end of that call.
// It also counts a handler between the end of a call that was moved and the reset of READING, which is much too rare for the
// 10 that handlers() expects.
static volatile sig_atomic_t reading, at_end;
static volatile unsigned moved_before;

static void calls_too(int s) {
  int e = errno;
  uint32_t w;

  (void)s;
  __atomic_add_fetch(&handled, 1, __ATOMIC_SEQ_CST);
  if (reading && counter(1) != moved_before)
    at_end++;
  CHECK(mrun_lseek(other, 400, SEEK_SET) == 400 && mrun_read(other, &w, 4) == 4 && w == 100);
  errno = e;
}

static int stop;
static void* sends(void* target) {
  while (!LOAD(stop)) {
    pthread_kill(*(pthread_t*)target, SIGUSR1);
    usleep(300);
  }
  return NULL;
}

// The words come in order, each once. In some of the calls the handler is the answer, not one that runs between calls.
static void handlers(void) {
  struct sigaction sa = {.sa_handler = calls_too, .sa_flags = SA_RESTART};
  pthread_t self = pthread_self(), t;

  CHECK((other = open(name, O_RDONLY)) > 0);
  sigaction(SIGUSR1, &sa, NULL);
  STORE(handled, 0);
  STORE(stop, 0);
  CHECK(pthread_create(&t, NULL, sends, &self) == 0);
  for (int round = 0; round < 1000 && LOAD(handled) < 300; round++) {
    CHECK(mrun_lseek(file, 0, SEEK_SET) == 0);
    for (uint32_t i = 0; i < 2000; i++) {
      uint32_t w = ~0u;

      moved_before = counter(1);
      reading = 1;
      ssize_t n = mrun_read(file, &w, 4);
      reading = 0;
      CHECK(n == 4 && w == i);
    }
  }
  STORE(stop, 1);
  CHECK(pthread_join(t, NULL) == 0);
  CHECK(LOAD(handled) >= 30 && (!direct || at_end >= 10));
  close(other);
}

// ---- Registers from outside ----

#ifdef __x86_64__
// Calls lseek until r15 changes, which only thread_set_state does. Returns the new value, or -1 if another register that
// a call keeps has changed.
extern long until_r15(int fd);
__asm__(
    ".text\n"
    "_until_r15:\n"
    "  pushq %rbx\n  pushq %rbp\n  pushq %r12\n  pushq %r13\n  pushq %r14\n  pushq %r15\n  subq $8, %rsp\n"
    "  movl %edi, %ebx\n  movl $0x111, %ebp\n  movl $0x222, %r12d\n  movl $0x333, %r13d\n  movq %rsp, %r14\n"
    "  xorl %r15d, %r15d\n"
    "1:\n"
    "  movl %ebx, %edi\n  xorl %esi, %esi\n  movl $1, %edx\n"
    "  call _mrun_lseek\n"
    "  testq %rax, %rax\n  jnz 2f\n"
    "  cmpq $0x111, %rbp\n  jne 2f\n"
    "  cmpq $0x222, %r12\n  jne 2f\n"
    "  cmpq $0x333, %r13\n  jne 2f\n"
    "  cmpq %rsp, %r14\n  jne 2f\n"
    "  testq %r15, %r15\n  jz 1b\n"
    "  movq %r15, %rax\n  jmp 3f\n"
    "2:\n  movq $-1, %rax\n"
    "3:\n"
    "  addq $8, %rsp\n  popq %r15\n  popq %r14\n  popq %r13\n  popq %r12\n  popq %rbp\n  popq %rbx\n"
    "  ret\n");

static int running;
static void* spins(void* a) {
  int fd = open(name, O_RDONLY);

  (void)a;
  STORE(running, 1);
  long r = until_r15(fd);
  close(fd);
  return (void*)r;
}

static void registers(void) {
  for (long i = 0; i < 100; i++) {
    x86_thread_state64_t s;
    mach_msg_type_number_t n = x86_THREAD_STATE64_COUNT;
    pthread_t t;
    void* r;

    STORE(running, 0);
    CHECK(pthread_create(&t, NULL, spins, NULL) == 0);
    mach_port_t p = pthread_mach_thread_np(t);
    char* top = pthread_get_stackaddr_np(t);
    while (!LOAD(running))
      sched_yield();
    for (volatile int k = 0; k < i * 200; k++)
      ;
    do { // the thread may still be before the loop
      CHECK(thread_suspend(p) == KERN_SUCCESS);
      CHECK(thread_get_state(p, x86_THREAD_STATE64, (thread_state_t)&s, &n) == KERN_SUCCESS);
      // Never the inside of the function of the helper, which begins there.
      CHECK(s.__rip < 0x4000000000 && s.__rsp < (uintptr_t)top && s.__rsp > (uintptr_t)top - pthread_get_stacksize_np(t));
      if (s.__rbp == 0x111 && s.__r13 == 0x333 && !s.__r15) {
        s.__r15 = 0x5000 + (unsigned long)i;
        CHECK(thread_set_state(p, x86_THREAD_STATE64, (thread_state_t)&s, n) == KERN_SUCCESS);
        CHECK(thread_resume(p) == KERN_SUCCESS);
        break;
      }
      CHECK(thread_resume(p) == KERN_SUCCESS);
      usleep(50);
    } while (1);
    CHECK(pthread_join(t, &r) == 0 && r == (void*)(0x5000 + i));
  }
}
#else
static void registers(void) {
}
#endif

// ---- New mappings ----

// A read into a private mapping of a large file (over 1 MB, AddressSpace::mapPrivate) that nobody has written yet gives the page
// another mapping, before the program runs on. Such a call never ends without the socket.
static void mappings(void) {
  unsigned moved = 0;

  // On a busy computer the loader often sleeps, and the call raises SIGSYS.
  for (int i = 0; i < 50 || (direct && moved < 10 && i < 5000); i++) {
    uint32_t* p = mmap(NULL, WORDS * 4, PROT_READ | PROT_WRITE, MAP_PRIVATE, file, 0);

    CHECK(p != MAP_FAILED && p[5000] == 5000);
    unsigned a = counter(0), m = counter(1);
    CHECK(pread(file, p + 5000, 8, 40) == 8);
    CHECK(counter(0) == a);
    moved += counter(1) - m;
    CHECK(p[4999] == 4999 && p[5000] == 10 && p[5001] == 11 && p[5002] == 5002);
    p[5000] = 7;
    CHECK(pread(file, p + 5001, 4, 80) == 4 && p[5000] == 7 && p[5001] == 20);
    CHECK(munmap(p, WORDS * 4) == 0);
  }
  CHECK(!direct || moved >= 10);
}

// ---- Calls that wait ----

static void nothing(int s) {
  (void)s;
  __atomic_add_fetch(&handled, 1, __ATOMIC_SEQ_CST);
}

static sigjmp_buf out;
static void leaves(int s) {
  (void)s;
  siglongjmp(out, 1);
}

static int fds[2], go, handled_first;
static void* writes_late(void* target) {
  while (!LOAD(go))
    usleep(100);
  usleep(3000);
  if (target)
    CHECK(pthread_kill(*(pthread_t*)target, SIGUSR2) == 0);
  usleep(3000);
  STORE(handled_first, LOAD(handled));
  CHECK(write(fds[1], "x", 1) == 1);
  return NULL;
}

static void waits(void) {
  pthread_t self = pthread_self(), t;
  struct sigaction sa = {.sa_handler = nothing};
  unsigned moved = 0;
  char c;

  STORE(go, 1);
  CHECK(pipe(fds) == 0);
  for (int i = 0; i < 20; i++) { // longer than the program looks for the answer
    CHECK(pthread_create(&t, NULL, writes_late, NULL) == 0);
    c = 0;
    unsigned m = counter(1);
    CHECK(read(fds[0], &c, 1) == 1 && c == 'x');
    moved += counter(1) - m;
    CHECK(pthread_join(t, NULL) == 0);
  }
  CHECK(!direct || moved >= 1);

  // The signal ends at least one read without SA_RESTART. With it, the handler runs at least once before there is something to
  // read, and the read still gets the byte. That it ran during the read and not before it is likely (writes_late() waits 3 ms),
  // but not checked. On a busy computer the signal can come before the read or be delivered late.
  for (int restart = 0; restart < 2; restart++) {
    int seen = 0;

    sa.sa_flags = restart ? SA_RESTART : 0;
    sigaction(SIGUSR2, &sa, NULL);
    for (int i = 0; i < 20 || (!seen && i < 1000); i++) {
      STORE(handled, 0);
      CHECK(pthread_create(&t, NULL, writes_late, &self) == 0);
      ssize_t n = read(fds[0], &c, 1);
      if (restart) {
        CHECK(n == 1);
      } else if (n != 1) {
        CHECK(n == -1 && errno == EINTR && LOAD(handled) == 1 && read(fds[0], &c, 1) == 1);
        seen++;
      }
      CHECK(pthread_join(t, NULL) == 0);
      if (restart)
        seen += handled_first; // before there was something to read
      // A signal that finds the thread inside the C library is delivered after it, maybe behind the join.
      for (int k = 0; !LOAD(handled) && k < 10000; k++)
        usleep(1000);
      CHECK(LOAD(handled) == 1);
    }
    CHECK(seen);
  }

  // Out of the call with siglongjmp: the next calls get their own answers.
  sa.sa_handler = leaves;
  sigaction(SIGUSR2, &sa, NULL);
  for (int i = 0; i < 20; i++) {
    STORE(go, 0);
    CHECK(pthread_create(&t, NULL, writes_late, &self) == 0);
    if (!sigsetjmp(out, 1)) {
      STORE(go, 1);
      for (;;) {
        mrun_read(fds[0], &c, 0);
        mrun_lseek(file, 12, SEEK_SET);
      }
    }
    for (int k = 1; k < 50; k++)
      CHECK(lseek(file, k * 4, SEEK_SET) == k * 4);
    CHECK(read(fds[0], &c, 1) == 1);
    CHECK(pthread_join(t, NULL) == 0);
  }
}

// ---- Processes and threads ----

static void* reads(void* a) {
  int fd = open(name, O_RDONLY);
  uint32_t i = 0, w;

  while (!LOAD(stop)) {
    CHECK(pread(fd, &w, 4, i * 4) == 4 && w == i);
    i = (i + 1) % WORDS;
  }
  CHECK(close(fd) == 0);
  return a;
}

static void check_calls(void) {
  uint32_t w;

  for (uint32_t i = 0; i < 100; i++)
    CHECK(pread(file, &w, 4, i * 4) == 4 && w == i);
}

static void processes(void) {
  pthread_t t[4];

  STORE(stop, 0);
  for (int i = 0; i < 4; i++)
    CHECK(pthread_create(&t[i], NULL, reads, NULL) == 0);
  for (int i = 0; i < 10; i++) {
    int st;
    pid_t pid = i % 2 ? vfork() : fork();

    CHECK(pid >= 0);
    if (!pid) {
      uint32_t w;
      if (i % 2)
        _exit(lseek(file, 0, SEEK_CUR) >= 0 && pread(file, &w, 4, 80) == 4 && w == 20 ? 0 : 3);
      check_calls();
      STORE(stop, 0);
      CHECK(pthread_create(&t[0], NULL, reads, NULL) == 0);
      check_calls();
      STORE(stop, 1);
      CHECK(pthread_join(t[0], NULL) == 0);
      _exit(0);
    }
    check_calls();
    CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0);
  }
  STORE(stop, 1);
  for (int i = 0; i < 4; i++)
    CHECK(pthread_join(t[i], NULL) == 0);
}

static void* calls_once(void* a) {
  check_calls();
  return a;
}

// A new thread uses the memory of one that has ended.
static void new_threads(void) {
  pthread_t t[3];

  for (int i = 0; i < 150; i++) {
    for (int k = 0; k < 3; k++)
      CHECK(pthread_create(&t[k], NULL, calls_once, NULL) == 0);
    for (int k = 0; k < 3; k++)
      CHECK(pthread_join(t[k], NULL) == 0);
  }
}

// read is no cancellation point here: the thread ends at the next one.
static void* is_cancelled(void* a) {
  char c;

  CHECK(read(fds[0], &c, 1) == 1);
  pthread_testcancel();
  return a;
}

static void cancellation(void) {
  pthread_t t;
  void* r;

  CHECK(pthread_create(&t, NULL, is_cancelled, NULL) == 0);
  usleep(2000);
  CHECK(pthread_cancel(t) == 0 && write(fds[1], "x", 1) == 1);
  CHECK(pthread_join(t, &r) == 0 && r == PTHREAD_CANCELED);
}

int main(void) {
  const char *expect = getenv("EXPECT"), *tmp = getenv("TMPDIR");
  static uint32_t words[WORDS];

  direct = expect && !strcmp(expect, "direct");
  snprintf(name, sizeof name, "%s/direct-file-calls.XXXXXX", tmp && strlen(tmp) < 30 ? tmp : "/tmp");
  CHECK((file = mkstemp(name)) >= 0);
  for (uint32_t i = 0; i < WORDS; i++)
    words[i] = i;
  CHECK(write(file, words, sizeof words) == sizeof words);
  results();
  handlers();
  registers();
  mappings();
  waits();
  processes();
  new_threads();
  cancellation();
  results();
  unlink(name);
  if (getenv("VERBOSE"))
    printf("%u calls without the socket, %u moved to it\n", counter(0), counter(1));
  puts("direct-file-calls: ok");
  return 0;
}
