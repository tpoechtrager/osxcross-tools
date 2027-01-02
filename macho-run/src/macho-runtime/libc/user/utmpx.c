/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The login records (utmpx): there are none, so every lookup finds nothing, and pututxline writes nothing. */
#include <stddef.h>
#include <utmpx.h>

void setutxent(void) {
}

void endutxent(void) {
}

struct utmpx* getutxent(void) {
  return NULL;
}

struct utmpx* getutxid(const struct utmpx* u) {
  (void)u;
  return NULL;
}

struct utmpx* getutxline(const struct utmpx* u) {
  (void)u;
  return NULL;
}

struct utmpx* pututxline(const struct utmpx* u) {
  (void)u;
  return NULL;
}
