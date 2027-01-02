/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* <crt_externs.h>: argc, argv and the program name of the process (_NSGetEnviron is in dylib-libc.c, and
   _NSGetMachExecuteHeader in dyld-images.c). __libc_init passes argc and argv. */
extern const char* __progname;

static int nx_argc;
static char** nx_argv;

void mrun_set_args(int argc, char** argv) {
  nx_argc = argc;
  nx_argv = argv;
}

int* _NSGetArgc(void) {
  return &nx_argc;
}

char*** _NSGetArgv(void) {
  return &nx_argv;
}

char** _NSGetProgname(void) {
  return (char**)&__progname;
}
