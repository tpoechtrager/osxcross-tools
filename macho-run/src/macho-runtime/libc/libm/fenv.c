/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* <fenv.h>: the exception flags and the rounding mode, with the constants and the fenv_t of the Darwin SDK
   (they are the bits of the registers). Exceptions are never trapped. */
#include <fenv.h>

#if defined(__aarch64__) || defined(__arm__)

#ifdef __aarch64__
static unsigned long long get_sr(void) {
  unsigned long long v;
  __asm__ volatile("mrs %0, fpsr" : "=r"(v));
  return v;
}

static void set_sr(unsigned long long v) {
  __asm__ volatile("msr fpsr, %0" : : "r"(v));
}

static unsigned long long get_cr(void) {
  unsigned long long v;
  __asm__ volatile("mrs %0, fpcr" : "=r"(v));
  return v;
}

static void set_cr(unsigned long long v) {
  __asm__ volatile("msr fpcr, %0" : : "r"(v));
}

/* The flags are in the status register, the rounding mode and the trap bits in the control register. */
const fenv_t _FE_DFL_ENV = {0, 0};
/* FPCR.FZ (bit 24), Apple's __fpcr_flush_to_zero; the headers of the open source macOS SDK lack the __fpcr_*
   names. */
#define FPCR_FZ 0x01000000ull
const fenv_t _FE_DFL_DISABLE_DENORMS_ENV = {0, FPCR_FZ};

static void get_env(fenv_t* e) {
  e->__fpsr = get_sr();
  e->__fpcr = get_cr();
}

static void set_env(const fenv_t* e) {
  set_sr(e->__fpsr);
  set_cr(e->__fpcr);
}
#else
static unsigned get_fpscr(void) {
  unsigned v;
  __asm__ volatile("vmrs %0, fpscr" : "=r"(v));
  return v;
}

static void set_fpscr(unsigned v) {
  __asm__ volatile("vmsr fpscr, %0" : : "r"(v));
}

static unsigned long long get_sr(void) {
  return get_fpscr();
}

static void set_sr(unsigned long long v) {
  set_fpscr((unsigned)((get_fpscr() & ~(unsigned)FE_ALL_EXCEPT) | (v & FE_ALL_EXCEPT)));
}

static unsigned long long get_cr(void) {
  return get_fpscr();
}

static void set_cr(unsigned long long v) {
  set_fpscr((unsigned)((get_fpscr() & (unsigned)FE_ALL_EXCEPT) | (v & ~(unsigned long long)FE_ALL_EXCEPT)));
}

const fenv_t _FE_DFL_ENV = {0, 0, 0, 0};

static void get_env(fenv_t* e) {
  e->__fpscr = get_fpscr();
}

static void set_env(const fenv_t* e) {
  set_fpscr(e->__fpscr);
}
#endif

#define TRAPS 0x9f00 /* the trap enable bits of the control register */

int feclearexcept(int e) {
  set_sr(get_sr() & ~(unsigned long long)(e & FE_ALL_EXCEPT));
  return 0;
}

int feraiseexcept(int e) {
  set_sr(get_sr() | (unsigned long long)(e & FE_ALL_EXCEPT));
  return 0;
}

int fetestexcept(int e) {
  return (int)get_sr() & e & FE_ALL_EXCEPT;
}

int fegetexceptflag(fexcept_t* f, int e) {
  *f = (fexcept_t)((int)get_sr() & e & FE_ALL_EXCEPT);
  return 0;
}

int fesetexceptflag(const fexcept_t* f, int e) {
  e &= FE_ALL_EXCEPT;
  set_sr((get_sr() & ~(unsigned long long)e) | (*f & e));
  return 0;
}

int fegetround(void) {
  return (int)get_cr() & FE_TOWARDZERO;
}

int fesetround(int r) {
  if (r & ~FE_TOWARDZERO)
    return 1;
  set_cr((get_cr() & ~(unsigned long long)FE_TOWARDZERO) | (unsigned)r);
  return 0;
}

int fegetenv(fenv_t* e) {
  get_env(e);
  return 0;
}

int fesetenv(const fenv_t* e) {
  set_env(e);
  return 0;
}

int feholdexcept(fenv_t* e) {
  get_env(e);
  set_sr(get_sr() & ~(unsigned long long)FE_ALL_EXCEPT);
  set_cr(get_cr() & ~(unsigned long long)TRAPS);
  return 0;
}

int feupdateenv(const fenv_t* e) {
  int raised = fetestexcept(FE_ALL_EXCEPT);

  set_env(e);
  feraiseexcept(raised);
  return 0;
}

#elif defined(__x86_64__) || defined(__i386__) /* the same fenv_t (x87 and SSE) */

/* The x87 flags and the SSE flags (mxcsr) are one set to the user: the flags are the union, and a change
   goes to both. The rounding mode is set in both units. */
const fenv_t _FE_DFL_ENV = {0x37f, 0, 0x1f80, {0}};
const fenv_t _FE_DFL_DISABLE_SSE_DENORMS_ENV = {0x37f, 0, 0x1f80 | 0x8040, {0}};

static unsigned get_mxcsr(void) {
  unsigned v;
  __asm__ volatile("stmxcsr %0" : "=m"(v));
  return v;
}

static void set_mxcsr(unsigned v) {
  __asm__ volatile("ldmxcsr %0" : : "m"(v));
}

static unsigned short get_fsw(void) {
  unsigned short v;
  __asm__ volatile("fnstsw %0" : "=am"(v));
  return v;
}

/* fnstenv/fldenv: 28 bytes; the control word is at offset 0, the status word at offset 4. */
static void x87_set_status(unsigned short flags) {
  unsigned short env[14];

  __asm__ volatile("fnstenv %0" : "=m"(env));
  env[2] = (unsigned short)((env[2] & ~FE_ALL_EXCEPT) | (flags & FE_ALL_EXCEPT));
  __asm__ volatile("fldenv %0" : : "m"(env));
}

int feclearexcept(int e) {
  e &= FE_ALL_EXCEPT;
  x87_set_status((unsigned short)(get_fsw() & ~e));
  set_mxcsr(get_mxcsr() & ~(unsigned)e);
  return 0;
}

int feraiseexcept(int e) {
  set_mxcsr(get_mxcsr() | (unsigned)(e & FE_ALL_EXCEPT));
  return 0;
}

int fetestexcept(int e) {
  return (int)(get_fsw() | get_mxcsr()) & e & FE_ALL_EXCEPT;
}

int fegetexceptflag(fexcept_t* f, int e) {
  *f = (fexcept_t)fetestexcept(e);
  return 0;
}

int fesetexceptflag(const fexcept_t* f, int e) {
  e &= FE_ALL_EXCEPT;
  feclearexcept(e);
  feraiseexcept(*f & e);
  return 0;
}

int fegetround(void) {
  unsigned short cw;

  __asm__ volatile("fnstcw %0" : "=m"(cw));
  return cw & FE_TOWARDZERO;
}

int fesetround(int r) {
  unsigned short cw;

  if (r & ~FE_TOWARDZERO)
    return 1;
  __asm__ volatile("fnstcw %0" : "=m"(cw));
  cw = (unsigned short)((cw & ~FE_TOWARDZERO) | r);
  __asm__ volatile("fldcw %0" : : "m"(cw));
  set_mxcsr((get_mxcsr() & ~(unsigned)(FE_TOWARDZERO << 3)) | ((unsigned)r << 3));
  return 0;
}

int fegetenv(fenv_t* e) {
  unsigned short cw;

  __asm__ volatile("fnstcw %0" : "=m"(cw));
  e->__control = cw;
  e->__status = get_fsw();
  e->__mxcsr = get_mxcsr();
  return 0;
}

int fesetenv(const fenv_t* e) {
  unsigned short env[14];

  __asm__ volatile("fnstenv %0" : "=m"(env));
  env[0] = e->__control;
  env[2] = e->__status;
  __asm__ volatile("fldenv %0" : : "m"(env));
  set_mxcsr(e->__mxcsr);
  return 0;
}

int feholdexcept(fenv_t* e) {
  fegetenv(e);
  feclearexcept(FE_ALL_EXCEPT);
  set_mxcsr(get_mxcsr() | 0x1f80);
  return 0;
}

int feupdateenv(const fenv_t* e) {
  int raised = fetestexcept(FE_ALL_EXCEPT);

  fesetenv(e);
  feraiseexcept(raised);
  return 0;
}

#endif

/* The rounding mode as FLT_ROUNDS: 0 toward zero, 1 to nearest, 2 upward, 3 downward. */
int __fegetfltrounds(void) {
  switch (fegetround()) {
    case FE_TOWARDZERO:
      return 0;
    case FE_UPWARD:
      return 2;
    case FE_DOWNWARD:
      return 3;
  }
  return 1;
}
