/* The registers that a program sees of code that has signed its return address: in a signal handler, and with
   thread_get_state. They have no signature, and the code goes on with the signed one. Exits with the number of the check
   that failed. */
#include <mach/mach.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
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

/* load(p): reads *p between pacibsp and autibsp. spin(p): the same until *p is not 0. The return addresses are
   load_return and spin_return. */
__asm__(".text\n\t.p2align 2\n"
        "_load: pacibsp\n\tldr w0, [x0]\n\tautibsp\n\tret\n"
        "_spin: pacibsp\n1: ldar w1, [x0]\n\tcbz w1, 1b\n\tautibsp\n\tret\n"
        "_call_load: pacibsp\n\tstp x29, x30, [sp, #-16]!\n\tbl _load\n_load_return: ldp x29, x30, [sp], #16\n\tretab\n"
        "_call_spin: pacibsp\n\tstp x29, x30, [sp, #-16]!\n\tbl _spin\n_spin_return: ldp x29, x30, [sp], #16\n\tretab\n");
extern int call_load(int* p) __asm__("_call_load");
extern void call_spin(int* p) __asm__("_call_spin");
extern char load_return[] __asm__("_load_return"), spin_return[] __asm__("_spin_return");

static int* page;
static uintptr_t seen;
static int go;

static void handler(int sig, siginfo_t* si, void* context) {
  ucontext_t* uc = context;

  (void)sig;
  if (si->si_addr != page || seen)
    _exit(90);
  seen = (uintptr_t)arm_thread_state64_get_lr(uc->uc_mcontext->__ss);
  mprotect(page, 16384, PROT_READ);
}

static void* thread(void* arg) {
  call_spin(&go);
  return arg;
}

int main(void) {
  struct sigaction sa;

  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = handler;
  sa.sa_flags = SA_SIGINFO;
  sigaction(SIGSEGV, &sa, 0);
  sigaction(SIGBUS, &sa, 0);
  page = mmap(0, 16384, PROT_NONE, MAP_ANON | MAP_PRIVATE, -1, 0);
  CHECK(1, call_load(page) == 0);
  CHECK(2, seen == (uintptr_t)load_return);

  pthread_t t;
  arm_thread_state64_t st;
  mach_msg_type_number_t n = ARM_THREAD_STATE64_COUNT;

  CHECK(3, !pthread_create(&t, 0, thread, &go));
  thread_t port = pthread_mach_thread_np(t);

  usleep(20000);
  CHECK(4, thread_suspend(port) == KERN_SUCCESS);
  CHECK(5, thread_get_state(port, ARM_THREAD_STATE64, (thread_state_t)&st, &n) == KERN_SUCCESS);
  CHECK(6, (uintptr_t)arm_thread_state64_get_lr(st) == (uintptr_t)spin_return);
  CHECK(7, thread_set_state(port, ARM_THREAD_STATE64, (thread_state_t)&st, n) == KERN_SUCCESS);
  __atomic_store_n(&go, 1, __ATOMIC_RELEASE);
  CHECK(8, thread_resume(port) == KERN_SUCCESS);
  void* r;

  CHECK(9, !pthread_join(t, &r) && r == &go);
  puts("done");
  return 0;
}
