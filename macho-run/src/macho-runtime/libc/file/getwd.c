/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* getwd(3): getcwd into a buffer of PATH_MAX bytes; a failure leaves its error text there. */
#include <errno.h>
#include <string.h>
#include <sys/param.h>
#include <unistd.h>

char* getwd(char* buf) {
  if (getcwd(buf, PATH_MAX))
    return buf;

  strlcpy(buf, strerror(errno), PATH_MAX);
  return NULL;
}
