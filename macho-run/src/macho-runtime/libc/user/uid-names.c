/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* user_from_uid and group_from_gid: the name of an id, or the id in decimal when it has none (null instead with
   nouser). A name stays valid: the answers are kept. */
#include <mrun-fork.h>
#include <grp.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct name {
  struct name* next;
  unsigned id;
  int known;
  char text[];
};

static volatile int names_lock;
MRUN_FORK_LOCK(names_lock, MRUN_RANK_CALLS_OUT);

/* kind is 'u' or 'g'. */
static const char* cached(struct name** list, unsigned id, int kind, int nouser) {
  struct name* n;

  mrun_lock(&names_lock);

  for (n = *list; n && n->id != id; n = n->next)
    ;

  if (!n) {
    const char* found = NULL;
    char number[12];

    if (kind == 'u') {
      struct passwd* p = getpwuid(id);
      found = p ? p->pw_name : NULL;
    } else {
      struct group* g = getgrgid(id);
      found = g ? g->gr_name : NULL;
    }

    snprintf(number, sizeof number, "%u", id);
    const char* text = found ? found : number;

    n = malloc(sizeof *n + strlen(text) + 1);
    if (n) {
      n->id = id;
      n->known = found != NULL;
      strcpy(n->text, text);
      n->next = *list;
      *list = n;
    }
  }

  mrun_unlock(&names_lock);
  return n && (n->known || !nouser) ? n->text : NULL;
}

char* user_from_uid(uid_t uid, int nouser) {
  static struct name* users;
  return (char*)cached(&users, uid, 'u', nouser);
}

char* group_from_gid(gid_t gid, int nogroup) {
  static struct name* groups;
  return (char*)cached(&groups, gid, 'g', nogroup);
}
