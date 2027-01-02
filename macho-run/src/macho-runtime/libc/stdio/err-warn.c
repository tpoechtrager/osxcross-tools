/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* err(3) and warn(3): "program: message: error text" on standard error, or on the stream of err_set_file. err and
   its relatives call the function of err_set_exit, then exit. */
#include <mrun-ptrauth.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const char* __progname;
extern void* _Block_copy(const void* block);

/* The start of a block (the Blocks ABI). */
struct exit_block {
  void* isa;
  int flags;
  int reserved;
  void (*MRUN_BLOCK_FUNCTION invoke)(void*, int);
};

static FILE* err_file; /* null is stderr */
static void (*exit_function)(int);
static struct exit_block* exit_block;

void err_set_file(void* file) {
  err_file = file;
}

void err_set_exit(void (*function)(int)) {
  exit_function = function;
  exit_block = 0;
}

void err_set_exit_b(void* block) {
  exit_block = block ? _Block_copy(block) : 0;
  exit_function = 0;
}

static void message(int with_code, int code, const char* fmt, va_list ap) {
  FILE* f = err_file ? err_file : stderr;

  fprintf(f, "%s: ", __progname);

  if (fmt) {
    vfprintf(f, fmt, ap);

    if (with_code)
      fputs(": ", f);
  }

  if (with_code)
    fputs(strerror(code), f);

  fputc('\n', f);
}

static _Noreturn void quit(int eval) {
  if (exit_function)
    exit_function(eval);
  else if (exit_block)
    exit_block->invoke(exit_block, eval);
  exit(eval);
}

void vwarnc(int code, const char* fmt, va_list ap) {
  message(1, code, fmt, ap);
}

void vwarn(const char* fmt, va_list ap) {
  message(1, errno, fmt, ap);
}

void vwarnx(const char* fmt, va_list ap) {
  message(0, 0, fmt, ap);
}

void verrc(int eval, int code, const char* fmt, va_list ap) {
  vwarnc(code, fmt, ap);
  quit(eval);
}

void verr(int eval, const char* fmt, va_list ap) {
  vwarn(fmt, ap);
  quit(eval);
}

void verrx(int eval, const char* fmt, va_list ap) {
  vwarnx(fmt, ap);
  quit(eval);
}

#define VARIADIC(last, call) \
  do {                       \
    va_list ap;              \
    va_start(ap, last);      \
    call;                    \
    va_end(ap);              \
  } while (0)

void warnc(int code, const char* fmt, ...) {
  VARIADIC(fmt, vwarnc(code, fmt, ap));
}

void warn(const char* fmt, ...) {
  VARIADIC(fmt, vwarn(fmt, ap));
}

void warnx(const char* fmt, ...) {
  VARIADIC(fmt, vwarnx(fmt, ap));
}

void errc(int eval, int code, const char* fmt, ...) {
  VARIADIC(fmt, verrc(eval, code, fmt, ap));
}

void err(int eval, const char* fmt, ...) {
  VARIADIC(fmt, verr(eval, fmt, ap));
}

void errx(int eval, const char* fmt, ...) {
  VARIADIC(fmt, verrx(eval, fmt, ap));
}
