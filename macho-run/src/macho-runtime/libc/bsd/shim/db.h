/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* getcap.c looks for <file>.db before it reads <file>. The runtime has no Berkeley DB: opening one fails, and only
   the text files are read. */
#include <stddef.h>

#define DB_HASH 1
#define DB_NEXT 7 /* unused, as the rest of the interface */

typedef struct {
  void* data;
  size_t size;
} DBT;

typedef struct __db {
  int (*close)(struct __db*);
  int (*get)(const struct __db*, const DBT*, DBT*, unsigned);
} DB;

#define dbopen(name, flags, mode, type, info) ((DB*)0)
#ifndef _POSIX_PATH_MAX
#define _POSIX_PATH_MAX 256 /* Darwin does not have it without _POSIX_C_SOURCE */
#endif
#ifndef O_CLOEXEC /* iOS 4.2 does not declare it */
#define O_CLOEXEC 0x1000000
#endif
