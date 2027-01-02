/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* getchar and tmpnam.
   tools/split-libc.py cuts one unit per global function out of this file. */
#include "../libc-shared.h"

int getchar(void) {
  return fgetc(stdin);
}

char* tmpnam(char* s) {
  static char buf[64];
  static int n;
  char* p = buf;
  int pid = getpid(), i, len = 0;
  char tmp[16];

  if (s)
    p = s;
  strcpy(p, "/tmp/oc-mrun-");
  p += strlen(p);

  for (i = pid; i; i /= 10)
    tmp[len++] = '0' + i % 10;
  while (len)
    *p++ = tmp[--len];
  *p++ = '.';
  int k = __atomic_fetch_add(&n, 1, __ATOMIC_RELAXED);
  *p++ = '0' + (k / 10) % 10;
  *p++ = '0' + k % 10;
  *p = 0;
  return s ? s : buf;
}
