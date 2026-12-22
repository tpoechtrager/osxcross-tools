/* Pointers with a wrong signature. argv[1] selects the case; each has to end the program, or to call the handler with
   argv[2] "handler". */
#include <ptrauth.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef int (*fn)(int);

static int target(int x) {
  return x + 1;
}

static void handler(int sig, siginfo_t* si, void* uc) {
  (void)si;
  (void)uc;
  static const char* const names[] = {"SIGTRAP", "SIGBUS", "SIGSEGV"};
  const char* n = names[sig == SIGTRAP ? 0 : sig == SIGBUS ? 1 : 2];

  write(1, n, strlen(n));
  _exit(42);
}

/* A call through a pointer that is authenticated with key IA and discriminator 0, as every C function pointer. */
__attribute__((noinline)) static int call(void* p) {
  int r;

  __asm__ volatile("mov x0, #1\n\tblraaz %1\n\tmov %w0, w0" : "=r"(r) : "r"(p)
                   : "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15",
                     "x16", "x17", "x30", "memory", "cc");
  return r;
}

/* Overwrites the return address in its own frame. */
__attribute__((noinline)) static int smash(void) {
  void** frame = __builtin_frame_address(0);

  __asm__ volatile("" ::: "x30", "memory");
  frame[1] = ptrauth_strip((void*)target, ptrauth_key_asia);
  __asm__ volatile("" ::: "memory");
  return 1;
}

int main(int argc, char** argv) {
  const char* mode = argc > 1 ? argv[1] : "";
  void* raw = ptrauth_strip((void*)target, ptrauth_key_asia);
  static int values[64];

  if (argc > 2) {
    struct sigaction sa;

    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = handler;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGTRAP, &sa, 0);
    sigaction(SIGBUS, &sa, 0);
    sigaction(SIGSEGV, &sa, 0);
  }
  if (call((void*)target) != 2)
    return 1;
  if (!strcmp(mode, "unsigned"))
    call(raw);
  else if (!strcmp(mode, "discriminator"))
    call(ptrauth_sign_unauthenticated(raw, ptrauth_key_asia, 1234));
  else if (!strcmp(mode, "key"))
    call(ptrauth_sign_unauthenticated(raw, ptrauth_key_asib, 0));
  else if (!strcmp(mode, "data-key"))
    call(ptrauth_sign_unauthenticated(raw, ptrauth_key_asda, 0));
  else if (!strcmp(mode, "return"))
    smash();
  else if (!strcmp(mode, "longjmp")) { /* an overwritten return address in the jmp_buf, 12th register */
    static jmp_buf env;

    if (!setjmp(env)) {
      ((void**)env)[11] = raw;
      longjmp(env, 1);
    }
  } else if (!strcmp(mode, "not-authenticated")) /* a branch to a signed pointer */
    __asm__ volatile("blr %0" ::"r"((void*)target) : "x30", "x0", "memory");
  else if (!strcmp(mode, "data")) {
    /* A data signature has 7 bits: among 64 pointers some are wrong for another discriminator. */
    for (int i = 0; i < 64; i++) {
      int* p = ptrauth_sign_unauthenticated(&values[i], ptrauth_key_asda, 1);

      __asm__ volatile("autda %0, %1" : "+r"(p) : "r"(2L));
      values[0] += *p;
    }
  } else if (!strcmp(mode, "trap"))
    printf("%d\n", ptrauth_auth_function((fn)ptrauth_sign_unauthenticated(raw, ptrauth_key_asia, 9), ptrauth_key_asia, 8) != 0);
  return 0;
}
