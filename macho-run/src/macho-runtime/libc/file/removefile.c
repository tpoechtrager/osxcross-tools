/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* removefile(3): recursive removal with confirm, error and status callbacks, on top of fts. The secure flags
   overwrite a regular file with one hard link before it is unlinked: random bytes (zeros for
   REMOVEFILE_SECURE_1_PASS_ZERO), in 1, 3, 7 or 35 passes. A host file system that writes elsewhere (copy on
   write, flash) keeps the old data whatever the flags say.
   The behavior is that of macOS 26 (tests/selftest/fs-removefile-print.c): without REMOVEFILE_RECURSIVE a
   directory is left alone and the call succeeds. Callbacks get the resolved path of a directory and of what is
   below it. REMOVEFILE_STOP from the confirm or status callback ends the call successfully, removefile_cancel
   makes it fail with ECANCELED. Without an error callback the first error ends the call. With one, only
   REMOVEFILE_STOP ends it; otherwise the call goes on and succeeds. Unknown flags are ignored. */
#include <errno.h>
#include <fcntl.h>
#include <fts.h>
#include <limits.h>
#include <removefile.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syslimits.h>
#include <unistd.h>

#ifndef AT_FDCWD /* iOS SDKs before 8 */
#define AT_FDCWD -2
#endif

extern void arc4random_buf(void*, size_t); /* not declared by the iPhoneOS 4.2 SDK */

/* The values of removefile.h; older SDKs lack some of the names. */
enum {
  FLAG_RECURSIVE = 1 << 0,
  FLAG_KEEP_PARENT = 1 << 1,
  FLAG_7_PASS = 1 << 2,
  FLAG_35_PASS = 1 << 3,
  FLAG_1_PASS = 1 << 4,
  FLAG_3_PASS = 1 << 5,
  FLAG_1_PASS_ZERO = 1 << 6,
  FLAG_CROSS_MOUNT = 1 << 7,
  FLAG_LONG_PATHS = 1 << 8
};

enum { KEY_CONFIRM = 1, KEY_CONFIRM_CTX, KEY_ERROR, KEY_ERROR_CTX, KEY_ERRNO, KEY_STATUS, KEY_STATUS_CTX, KEY_FTSENT };

struct _removefile_state {
  removefile_callback_t confirm, error, status;
  void *confirm_ctx, *error_ctx, *status_ctx;
  int error_num;
  volatile int cancelled;
  FTSENT* ent;
};

removefile_state_t removefile_state_alloc(void) {
  return calloc(1, sizeof(struct _removefile_state));
}

int removefile_state_free(removefile_state_t state) {
  free(state);
  return 0;
}

int removefile_state_get(removefile_state_t state, uint32_t key, void* dst) {
  if (!state || !dst)
    goto invalid;

  switch (key) {
    case KEY_CONFIRM: *(removefile_callback_t*)dst = state->confirm; return 0;
    case KEY_CONFIRM_CTX: *(void**)dst = state->confirm_ctx; return 0;
    case KEY_ERROR: *(removefile_callback_t*)dst = state->error; return 0;
    case KEY_ERROR_CTX: *(void**)dst = state->error_ctx; return 0;
    case KEY_ERRNO: *(int*)dst = state->error_num; return 0;
    case KEY_STATUS: *(removefile_callback_t*)dst = state->status; return 0;
    case KEY_STATUS_CTX: *(void**)dst = state->status_ctx; return 0;
    case KEY_FTSENT: *(FTSENT**)dst = state->ent; return 0;
  }

invalid:
  errno = EINVAL;
  return -1;
}

int removefile_state_set(removefile_state_t state, uint32_t key, const void* value) {
  if (!state)
    goto invalid;

  switch (key) {
    case KEY_CONFIRM: state->confirm = (removefile_callback_t)value; return 0;
    case KEY_CONFIRM_CTX: state->confirm_ctx = (void*)value; return 0;
    case KEY_ERROR: state->error = (removefile_callback_t)value; return 0;
    case KEY_ERROR_CTX: state->error_ctx = (void*)value; return 0;
    case KEY_STATUS: state->status = (removefile_callback_t)value; return 0;
    case KEY_STATUS_CTX: state->status_ctx = (void*)value; return 0;
  }

invalid:
  errno = EINVAL;
  return -1;
}

int removefile_cancel(removefile_state_t state) {
  if (!state) {
    errno = EINVAL;
    return -1;
  }

  state->cancelled = 1;
  return 0;
}

static int overwrite(const char* path, const struct stat* st, unsigned flags) {
  int passes = flags & FLAG_35_PASS ? 35 : flags & FLAG_7_PASS ? 7 : flags & FLAG_3_PASS ? 3
               : flags & (FLAG_1_PASS | FLAG_1_PASS_ZERO) ? 1 : 0;
  unsigned char buf[4096];

  if (!passes || !S_ISREG(st->st_mode) || st->st_nlink != 1 || !st->st_size)
    return 0;

  int fd = open(path, O_WRONLY | O_NOFOLLOW);

  if (fd < 0)
    return -1;

  for (int pass = 0; pass < passes; pass++) {
    memset(buf, 0, sizeof buf);

    for (off_t at = 0; at < st->st_size;) {
      size_t n = st->st_size - at < (off_t)sizeof buf ? (size_t)(st->st_size - at) : sizeof buf;

      if (!(flags & FLAG_1_PASS_ZERO) || passes > 1)
        arc4random_buf(buf, n);

      ssize_t w = pwrite(fd, buf, n, at);

      if (w <= 0)
        goto fail;
      at += w;
    }

    if (fsync(fd))
      goto fail;
  }

  return close(fd);

fail: {
    int saved = errno;

    close(fd);
    errno = saved;
    return -1;
  }
}

/* How a call goes on: GO, END (successfully) or FAIL (with errno set). */
enum { GO, END, FAIL };

static int cancelled(removefile_state_t state) {
  if (!state || !state->cancelled)
    return 0;
  state->error_num = ECANCELED;
  errno = ECANCELED;
  return 1;
}

static int failed(removefile_state_t state, const char* path, int e) {
  if (state) {
    state->error_num = e;

    if (state->error) {
      int answer = state->error(state, path, state->error_ctx);

      if (cancelled(state))
        return FAIL;
      if (answer != REMOVEFILE_STOP)
        return GO;
    }
  }

  errno = e;
  return FAIL;
}

/* The answer of the confirm callback in *ANSWER. */
static int confirm(removefile_state_t state, const char* path, int* answer) {
  *answer = REMOVEFILE_PROCEED;

  if (state && state->confirm)
    *answer = state->confirm(state, path, state->confirm_ctx);

  if (cancelled(state))
    return FAIL;
  return *answer == REMOVEFILE_STOP ? END : GO;
}

static int removed(removefile_state_t state, const char* path) {
  int answer = REMOVEFILE_PROCEED;

  if (state && state->status)
    answer = state->status(state, path, state->status_ctx);

  if (cancelled(state))
    return FAIL;
  return answer == REMOVEFILE_STOP ? END : GO;
}

/* Removes the file or the empty directory PATH. */
static int remove_one(removefile_state_t state, const char* accpath, const char* path, const struct stat* st,
                      unsigned flags) {
  if (S_ISDIR(st->st_mode) ? rmdir(accpath) : overwrite(accpath, st, flags) || unlink(accpath))
    return failed(state, path, errno);
  return removed(state, path);
}

static int remove_tree(char* path, removefile_state_t state, unsigned flags) {
  char* argv[] = {path, NULL};
  int options = FTS_PHYSICAL | (flags & FLAG_CROSS_MOUNT ? 0 : FTS_XDEV) | (flags & FLAG_LONG_PATHS ? 0 : FTS_NOCHDIR);
  FTS* fts = fts_open(argv, options, NULL);
  FTSENT* e;
  int next = GO, answer;

  if (!fts)
    return FAIL;

  while (next == GO && (errno = 0, e = fts_read(fts))) {
    if (state)
      state->ent = e;

    if (cancelled(state)) {
      next = FAIL;
      break;
    }

    if (e->fts_info == FTS_DP) {
      if (e->fts_number)
        continue;
      if (e->fts_level == FTS_ROOTLEVEL && (flags & FLAG_KEEP_PARENT))
        next = removed(state, e->fts_path); /* the status callback is called, too */
      else
        next = remove_one(state, e->fts_accpath, e->fts_path, e->fts_statp, flags);
      continue;
    }

    /* an entry that cannot be read is confirmed, too */
    next = confirm(state, e->fts_path, &answer);

    if (next != GO)
      break;

    if (answer == REMOVEFILE_SKIP) {
      if (e->fts_info == FTS_D) {
        e->fts_number = 1;
        fts_set(fts, e, FTS_SKIP);
      }
    } else if (e->fts_info == FTS_DNR || e->fts_info == FTS_ERR || e->fts_info == FTS_NS) {
      next = failed(state, e->fts_path, e->fts_errno);
    } else if (e->fts_info != FTS_D) {
      next = remove_one(state, e->fts_accpath, e->fts_path, e->fts_statp, flags);
    }
  }

  if (next == GO && errno)
    next = FAIL;

  int saved = errno;

  fts_close(fts);

  if (state)
    state->ent = NULL;
  errno = saved;
  return next;
}

int removefileat(int fd, const char* path, removefile_state_t state, removefile_flags_t flags) {
  char full[PATH_MAX], resolved[PATH_MAX];
  struct stat st;
  int answer, next;

  if (!path) {
    errno = EINVAL;
    return -1;
  }

  if (fd != AT_FDCWD && path[0] != '/') {
    char dir[PATH_MAX];

    if (fstat(fd, &st))
      return -1;
    if (!S_ISDIR(st.st_mode)) {
      errno = ENOTDIR;
      return -1;
    }
    if (fcntl(fd, F_GETPATH, dir) < 0)
      return -1;
    if (snprintf(full, sizeof full, "%s/%s", dir, path) >= (int)sizeof full) {
      errno = ENAMETOOLONG;
      return -1;
    }
    path = full;
  }

  if (state) {
    state->cancelled = 0;
    state->error_num = 0;
  }

  int missing = lstat(path, &st) ? errno : 0;

  if (!missing && S_ISDIR(st.st_mode)) {
    if (!realpath(path, resolved))
      return -1;

    if (flags & FLAG_RECURSIVE)
      return remove_tree(resolved, state, flags) == FAIL ? -1 : 0;

    next = confirm(state, resolved, &answer);
    if (next == GO && answer != REMOVEFILE_SKIP)
      next = removed(state, resolved);
  } else {
    next = confirm(state, path, &answer);
    if (next == GO && answer != REMOVEFILE_SKIP)
      next = missing ? failed(state, path, missing) : remove_one(state, path, path, &st, flags);
  }

  return next == FAIL ? -1 : 0;
}

int removefile(const char* path, removefile_state_t state, removefile_flags_t flags) {
  return removefileat(AT_FDCWD, path, state, flags);
}
