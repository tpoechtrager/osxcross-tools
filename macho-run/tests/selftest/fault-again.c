/* An access that the protection of a page forbids faults every time, also after a handler has caught the fault
   and after other accesses, after mprotect, and in another thread. */
#include <ptrauth.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static sigjmp_buf env;
static volatile uintptr_t faultAddr;
static size_t pg;
static int errors;

static void onFault(int sig, siginfo_t* si, void* context) {
  (void)sig, (void)context;
  faultAddr = (uintptr_t)si->si_addr;
  siglongjmp(env, 1);
}

typedef int (*Fn)(void);

static void readAt(volatile uint8_t* p) { (void)*p; }
static void writeAt(volatile uint8_t* p) { *p = 1; }

static void callAt(volatile uint8_t* p) {
  Fn f = (Fn)ptrauth_sign_unauthenticated((void*)p, ptrauth_key_asia, 0);
  (void)f();
}

/* The access of A at P faults, COUNT times in a row. */
static void faults(const char* what, void (*a)(volatile uint8_t*), volatile uint8_t* p, int count) {
  for (int i = 0; i < count; i++) {
    faultAddr = 0;
    if (!sigsetjmp(env, 1)) {
      a(p);
      printf("%s: access %d did not fault\n", what, i + 1);
      errors++;
      return;
    }
    if (faultAddr != (uintptr_t)p) {
      printf("%s: fault address %lx, expected %lx\n", what, (unsigned long)faultAddr, (unsigned long)(uintptr_t)p);
      errors++;
      return;
    }
  }
}

static void* otherThread(void* p) {
  faults("read in another thread", readAt, p, 2);
  faults("write in another thread", writeAt, p, 2);
  return 0;
}

/* A function that returns 42, as machine code. */
static void code42(void* p) {
#if defined(__x86_64__) || defined(__i386__)
  static const unsigned char c[] = {0xb8, 0x2a, 0, 0, 0, 0xc3}; /* mov eax, 42; ret */
#elif defined(__aarch64__)
  static const unsigned c[] = {0x52800540, 0xd65f03c0}; /* mov w0, #42; ret */
#else
  static const unsigned c[] = {0xe3a0002a, 0xe12fff1e}; /* ARM: mov r0, #42; bx lr */
#endif
  memcpy(p, c, sizeof c);
  __builtin___clear_cache((char*)p, (char*)p + sizeof c);
}

static void runs(const char* what, uint8_t* p) {
  if (sigsetjmp(env, 1)) {
    printf("%s: the code faulted\n", what);
    errors++;
    return;
  }
  Fn f = (Fn)ptrauth_sign_unauthenticated((void*)p, ptrauth_key_asia, 0);
  for (int i = 0; i < 100; i++)
    if (f() != 42) {
      printf("%s: wrong result\n", what);
      errors++;
      return;
    }
}

int main(void) {
  struct sigaction sa;
  uint8_t* p;
  pthread_t t;

  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = onFault;
  sa.sa_flags = SA_SIGINFO;
  sigaction(SIGSEGV, &sa, 0);
  sigaction(SIGBUS, &sa, 0);
  pg = (size_t)getpagesize();
  p = mmap(0, 4 * pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  if (p == MAP_FAILED)
    return 2;
  memset(p, 7, 4 * pg);

  mprotect(p + pg, pg, PROT_NONE);
  faults("PROT_NONE read", readAt, p + pg, 3);
  readAt(p);
  readAt(p + 2 * pg);
  faults("PROT_NONE read after other reads", readAt, p + pg, 2);
  faults("PROT_NONE write", writeAt, p + pg + 8, 3);
  faults("PROT_NONE read after writes", readAt, p + pg + 8, 2);
  pthread_create(&t, 0, otherThread, p + pg);
  pthread_join(t, 0);
  faults("PROT_NONE read after the thread", readAt, p + pg, 1);

  /* Accesses that succeed before the protection changes. */
  mprotect(p + pg, pg, PROT_READ | PROT_WRITE);
  readAt(p + pg);
  writeAt(p + pg);
  mprotect(p + pg, pg, PROT_READ);
  readAt(p + pg);
  faults("read-only write", writeAt, p + pg, 3);
  readAt(p + pg);
  mprotect(p + pg, pg, PROT_NONE);
  faults("read after read-only became PROT_NONE", readAt, p + pg, 2);
  mprotect(p + pg, pg, PROT_READ | PROT_WRITE);
  writeAt(p + pg);
  mprotect(p + pg, pg, PROT_NONE);
  faults("read after writable became PROT_NONE", readAt, p + pg, 2);
  mprotect(p + pg, pg, PROT_READ | PROT_WRITE);
  writeAt(p + pg);
  mprotect(p + pg, pg, PROT_READ);
  faults("write after writable became read-only", writeAt, p + pg, 2);

  /* Code. */
  mprotect(p + 2 * pg, pg, PROT_READ | PROT_WRITE);
  code42(p + 2 * pg);
  faults("call of writable memory", callAt, p + 2 * pg, 3);
  readAt(p + 2 * pg);
  faults("call of writable memory after a read", callAt, p + 2 * pg, 2);
  mprotect(p + 2 * pg, pg, PROT_READ | PROT_EXEC);
  runs("executable", p + 2 * pg);
  mprotect(p + 2 * pg, pg, PROT_READ);
  faults("call after the code became read-only", callAt, p + 2 * pg, 2);
  mprotect(p + 2 * pg, pg, PROT_READ | PROT_EXEC);
  runs("executable again", p + 2 * pg);
  mprotect(p + 2 * pg, pg, PROT_NONE);
  faults("call of PROT_NONE", callAt, p + 2 * pg, 2);
  faults("read of PROT_NONE code", readAt, p + 2 * pg, 2);

  printf("%d errors\n", errors);
  return errors != 0;
}
