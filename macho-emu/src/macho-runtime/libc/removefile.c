/* removefile(3): recursive removal with confirm, error and status callbacks, on top of fts. The secure flags
   overwrite a regular file with one hard link before it is unlinked: random bytes (zeros for
   REMOVEFILE_SECURE_1_PASS_ZERO), in 1, 3, 7 or 35 passes. A host file system that writes elsewhere (copy on
   write, flash) keeps the old data whatever the flags say.
   Without an error callback the first error ends the call. With one, REMOVEFILE_STOP ends it and the other
   results continue; the call then succeeds. */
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
  FLAG_LONG_PATHS = 1 << 8,
  FLAG_ALL = (1 << 12) - 1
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

/* Returns 1 when the call ends with the error E. */
static int failed(removefile_state_t state, const char* path, int e) {
  if (state) {
    state->error_num = e;

    if (state->error && state->error(state, path, state->error_ctx) != REMOVEFILE_STOP)
      return 0;
  }

  errno = e;
  return 1;
}

static int confirm(removefile_state_t state, const char* path) {
  return state && state->confirm ? state->confirm(state, path, state->confirm_ctx) : REMOVEFILE_PROCEED;
}

/* Removes the file or the empty directory PATH; 1 when the call ends with an error. */
static int remove_one(removefile_state_t state, const char* accpath, const char* path, const struct stat* st,
                      unsigned flags) {
  if (S_ISDIR(st->st_mode) ? rmdir(accpath) : overwrite(accpath, st, flags) || unlink(accpath))
    return failed(state, path, errno);

  if (state && state->status && state->status(state, path, state->status_ctx) == REMOVEFILE_STOP) {
    errno = ECANCELED;
    return 1;
  }

  return 0;
}

static int remove_tree(char* path, removefile_state_t state, unsigned flags) {
  char* argv[] = {path, NULL};
  int options = FTS_PHYSICAL | (flags & FLAG_CROSS_MOUNT ? 0 : FTS_XDEV) | (flags & FLAG_LONG_PATHS ? 0 : FTS_NOCHDIR);
  FTS* fts = fts_open(argv, options, NULL);
  FTSENT* e;
  int rc = 0;

  if (!fts)
    return -1;

  while (!rc && (errno = 0, e = fts_read(fts))) {
    if (state) {
      state->ent = e;

      if (state->cancelled) {
        errno = ECANCELED;
        rc = -1;
        break;
      }
    }

    switch (e->fts_info) {
      case FTS_DNR:
      case FTS_ERR:
      case FTS_NS:
        rc = -failed(state, e->fts_path, e->fts_errno);
        break;
      case FTS_DP:
        if (!e->fts_number && !(e->fts_level == FTS_ROOTLEVEL && (flags & FLAG_KEEP_PARENT)))
          rc = -remove_one(state, e->fts_accpath, e->fts_path, e->fts_statp, flags);
        break;
      default: {
        int answer = confirm(state, e->fts_path);

        if (answer == REMOVEFILE_STOP) {
          errno = ECANCELED;
          rc = -1;
        } else if (answer == REMOVEFILE_SKIP) {
          if (e->fts_info == FTS_D) {
            e->fts_number = 1;
            fts_set(fts, e, FTS_SKIP);
          }
        } else if (e->fts_info != FTS_D) {
          rc = -remove_one(state, e->fts_accpath, e->fts_path, e->fts_statp, flags);
        }
      }
    }
  }

  if (!rc && errno)
    rc = -1;

  int saved = errno;

  fts_close(fts);

  if (state)
    state->ent = NULL;
  errno = saved;
  return rc;
}

int removefileat(int fd, const char* path, removefile_state_t state, removefile_flags_t flags) {
  char full[PATH_MAX];
  struct stat st;

  if (!path || (flags & ~(removefile_flags_t)FLAG_ALL)) {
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
    if (!*path) {
      errno = ENOENT;
      return -1;
    }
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

  if (lstat(path, &st))
    return -1;

  if (S_ISDIR(st.st_mode)) {
    if (flags & FLAG_RECURSIVE) {
      char* copy = strdup(path);

      if (!copy)
        return -1;

      int rc = remove_tree(copy, state, flags);
      int saved = errno;

      free(copy);
      errno = saved;
      return rc;
    }

    if (flags & FLAG_KEEP_PARENT)
      return 0;
  }

  int answer = confirm(state, path);

  if (answer == REMOVEFILE_STOP) {
    errno = ECANCELED;
    return -1;
  }

  if (answer == REMOVEFILE_SKIP)
    return 0;
  return -remove_one(state, path, path, &st, flags);
}

int removefile(const char* path, removefile_state_t state, removefile_flags_t flags) {
  return removefileat(AT_FDCWD, path, state, flags);
}
