/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* getcontext, setcontext, makecontext and swapcontext. The registers are kept in __mcontext_data of the
   ucontext_t, in the layout of ucontext.S (not in that of Darwin's mcontext). */
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE
#include <mrun-ptrauth.h>
#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <ucontext.h>
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

#include "ucontext-offsets.h"

_Static_assert(offsetof(ucontext_t, __mcontext_data) == CONTEXT_OFFSET, "CONTEXT_OFFSET");

extern void mrun_context_load(const void* regs) __attribute__((noreturn));
extern void mrun_context_start(void);

#define REGS(uc) ((unsigned char*)&(uc)->__mcontext_data)
/* A saved register; arm64_32 has 64 bit registers and 32 bit pointers. */
#if defined(__arm64__)
typedef uint64_t context_register;
#else
typedef uintptr_t context_register;
#endif
#define REG(uc, offset) (*(context_register*)(REGS(uc) + (offset)))

/* The end of getcontext (ucontext.S). */
int mrun_getcontext_finish(ucontext_t* uc) {
  uc->uc_mcontext = (void*)&uc->__mcontext_data;
  uc->uc_mcsize = sizeof uc->__mcontext_data;
  sigprocmask(SIG_BLOCK, 0, &uc->uc_sigmask);
  return 0;
}

int setcontext(const ucontext_t* uc) {
  sigprocmask(SIG_SETMASK, &uc->uc_sigmask, 0);
  mrun_context_load(&uc->__mcontext_data);
}

int mrun_swapcontext_finish(ucontext_t* old, const ucontext_t* uc) {
  mrun_getcontext_finish(old);
  return setcontext(uc);
}

/* The function of makecontext has returned. */
void mrun_context_end(const ucontext_t* link) {
  if (link)
    setcontext(link);
  exit(0);
}

void makecontext(ucontext_t* uc, void (*function)(), int argc, ...) {
  int in_registers = argc < CONTEXT_REGISTER_ARGS ? argc : CONTEXT_REGISTER_ARGS;
  int on_stack = argc - in_registers;
  uintptr_t top = (uintptr_t)uc->uc_stack.ss_sp + uc->uc_stack.ss_size;
  uintptr_t sp = (top - (uintptr_t)on_stack * sizeof(int) * CONTEXT_STACK_SLOT) & ~(uintptr_t)15;
  va_list ap;
  va_start(ap, argc);
  for (int i = 0; i < argc; i++) {
    /* The arguments are ints; on 64 bit a pointer passed here keeps all its bits in the registers. */
    long value = va_arg(ap, long);
    if (i < CONTEXT_REGISTER_ARGS)
      REG(uc, CONTEXT_ARGS + (size_t)i * sizeof(context_register)) = (uintptr_t)value;
    else
      ((int*)sp)[(i - CONTEXT_REGISTER_ARGS) * CONTEXT_STACK_SLOT] = (int)value;
  }
  va_end(ap);
  REG(uc, CONTEXT_SP) = sp;
#ifdef __arm64e__
  REG(uc, CONTEXT_PC) = (uintptr_t)ptrauth_sign_unauthenticated((void*)MRUN_FUNCTION_ADDRESS(mrun_context_start), ptrauth_key_asib, sp);
#else
  REG(uc, CONTEXT_PC) = (uintptr_t)&mrun_context_start;
#endif
  REG(uc, CONTEXT_FP) = 0;
  REG(uc, CONTEXT_FUNCTION) = (uintptr_t)function;
  REG(uc, CONTEXT_LINK) = (uintptr_t)uc->uc_link;
}
