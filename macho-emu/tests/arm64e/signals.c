/* Signal handlers, the thread state that they get and change, and the alternate stack. Exits with the number of the
   check that failed. */
#include <mach/mach.h>
#include <ptrauth.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <unistd.h>

#define CHECK(n, cond) \
  do { \
    if (!(cond)) { \
      printf("check %d failed\n", n); \
      exit(n); \
    } \
  } while (0)

static volatile int count, on_alt;
static char* altstack;
static void* fault_address;
static uintptr_t fault_pc, fault_sp;

static void plain(int sig) {
  count += sig;
}

static void info_handler(int sig, siginfo_t* si, void* uc) {
  char here;

  (void)uc;
  count += sig;
  on_alt = &here >= altstack && &here < altstack + SIGSTKSZ;
  if (si->si_signo != sig)
    _exit(90);
}

__attribute__((noinline)) static int resumed(void) {
  return 77;
}

/* Returns from the function that faulted to its caller, through another function. */
static void fault_handler(int sig, siginfo_t* si, void* context) {
  ucontext_t* uc = context;

  (void)sig;
  fault_address = si->si_addr;
  fault_pc = (uintptr_t)arm_thread_state64_get_pc(uc->uc_mcontext->__ss);
  fault_sp = (uintptr_t)arm_thread_state64_get_sp(uc->uc_mcontext->__ss);
  arm_thread_state64_set_pc_fptr(uc->uc_mcontext->__ss, &resumed);
}

__attribute__((noinline, naked)) static int load(int* p) {
  __asm__("ldr w0, [x0]\n\tret");
}

int main(void) {
  struct sigaction sa;
  stack_t st;

  signal(SIGUSR1, plain);
  raise(SIGUSR1);
  CHECK(1, count == SIGUSR1);
  CHECK(2, signal(SIGUSR1, SIG_IGN) == plain);
  raise(SIGUSR1);
  CHECK(3, count == SIGUSR1);

  altstack = malloc(SIGSTKSZ);
  st.ss_sp = altstack;
  st.ss_size = SIGSTKSZ;
  st.ss_flags = 0;
  CHECK(4, !sigaltstack(&st, 0));
  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = info_handler;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
  CHECK(5, !sigaction(SIGUSR2, &sa, 0));
  count = 0;
  kill(getpid(), SIGUSR2);
  CHECK(6, count == SIGUSR2 && on_alt);
  CHECK(7, !sigaction(SIGUSR2, 0, &sa) && sa.sa_sigaction == info_handler);

  sa.sa_sigaction = fault_handler;
  sigaction(SIGSEGV, &sa, 0);
  sigaction(SIGBUS, &sa, 0);
  int* page = mmap(0, 16384, PROT_NONE, MAP_ANON | MAP_PRIVATE, -1, 0);

  CHECK(8, load(page + 3) == 77);
  CHECK(9, fault_address == page + 3 && fault_sp > 0x10000);
  CHECK(10, fault_pc == (uintptr_t)ptrauth_strip((void*)load, ptrauth_key_asia));
  puts("done");
  return 0;
}
