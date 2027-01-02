/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* quick_exit runs the functions of at_quick_exit only, the last one first, and does not write out the streams. */
#include <mrun-fork.h>
#include <stdlib.h>
#include <unistd.h>

struct handler {
  struct handler* next;
  void (*function)(void);
};

static struct handler* handlers;
static volatile int handlers_lock;
MRUN_FORK_LOCK(handlers_lock, MRUN_RANK_OUTER);

int at_quick_exit(void (*function)(void)) {
  struct handler* h = malloc(sizeof *h);

  if (!h)
    return 1;
  h->function = function;
  mrun_lock(&handlers_lock);
  h->next = handlers;
  handlers = h;
  mrun_unlock(&handlers_lock);
  return 0;
}

_Noreturn void quick_exit(int status) {
  for (;;) { /* a handler may register more */
    struct handler* h;

    mrun_lock(&handlers_lock);
    h = handlers;
    if (h)
      handlers = h->next;
    mrun_unlock(&handlers_lock);
    if (!h)
      break;
    h->function();
  }

  _exit(status);
}
